#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>

#include "network/iocp/io_operation.hpp"

#include <atomic>
#include <cstddef>
#include <functional>
#include <thread>
#include <vector>

namespace network {

using IoCompletionHandler =
    std::function<void(ULONG_PTR completion_key, IoOperation* operation, DWORD bytes, bool success)>;

class IocpPort {
public:
    IocpPort() = default;
    ~IocpPort();

    IocpPort(const IocpPort&) = delete;
    IocpPort& operator=(const IocpPort&) = delete;

    [[nodiscard]] bool create(std::size_t worker_threads, IoCompletionHandler handler);
    [[nodiscard]] bool associate(SOCKET socket, ULONG_PTR completion_key);
    void shutdown();
    [[nodiscard]] bool valid() const noexcept { return iocp_ != nullptr; }
    [[nodiscard]] std::size_t worker_count() const noexcept { return workers_.size(); }

private:
    void worker_loop();

    HANDLE iocp_{nullptr};
    IoCompletionHandler handler_;
    std::vector<std::thread> workers_;
    std::atomic<bool> running_{false};
};

}  // namespace network
