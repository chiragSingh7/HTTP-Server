#include "network/iocp/iocp_port.hpp"

#include "utils/logger.hpp"

#include <format>

namespace network {

IocpPort::~IocpPort() { shutdown(); }

bool IocpPort::create(const std::size_t worker_threads, IoCompletionHandler handler) {
    if (iocp_ != nullptr) {
        return true;
    }

    handler_ = std::move(handler);

    iocp_ = ::CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 0);
    if (iocp_ == nullptr) {
        utils::Logger::error("CreateIoCompletionPort failed");
        return false;
    }

    const std::size_t thread_count = worker_threads == 0 ? 1 : worker_threads;
    running_.store(true, std::memory_order_release);
    workers_.reserve(thread_count);

    for (std::size_t i = 0; i < thread_count; ++i) {
        workers_.emplace_back([this] { worker_loop(); });
    }

    return true;
}

bool IocpPort::associate(const SOCKET socket, const ULONG_PTR completion_key) {
    if (iocp_ == nullptr || socket == INVALID_SOCKET) {
        return false;
    }

    return ::CreateIoCompletionPort(reinterpret_cast<HANDLE>(socket),
                                    iocp_,
                                    completion_key,
                                    0) != nullptr;
}

void IocpPort::shutdown() {
    running_.store(false, std::memory_order_release);

    if (iocp_ != nullptr) {
        for (std::size_t i = 0; i < workers_.size(); ++i) {
            ::PostQueuedCompletionStatus(iocp_, 0, 0, nullptr);
        }
    }

    for (auto& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }

    workers_.clear();

    if (iocp_ != nullptr) {
        ::CloseHandle(iocp_);
        iocp_ = nullptr;
    }
}

void IocpPort::worker_loop() {
    while (running_.load(std::memory_order_acquire)) {
        DWORD bytes_transferred = 0;
        ULONG_PTR completion_key = 0;
        OVERLAPPED* overlapped = nullptr;

        const BOOL ok = ::GetQueuedCompletionStatus(iocp_,
                                                    &bytes_transferred,
                                                    &completion_key,
                                                    &overlapped,
                                                    INFINITE);

        if (overlapped == nullptr) {
            continue;
        }

        IoOperation* operation = operation_from_overlapped(overlapped);
        const bool success = ok == TRUE;

        if (handler_) {
            handler_(completion_key, operation, bytes_transferred, success);
        }
    }
}

}  // namespace network
