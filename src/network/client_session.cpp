#include "network/client_session.hpp"

#include "network/iocp/iocp_port.hpp"
#include "protocol/serializer.hpp"
#include "utils/logger.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>

#include <cstring>
#include <format>
#include <utility>

namespace network {

ClientSession::ClientSession(const std::uint64_t id,
                             Socket socket,
                             const std::size_t recv_buffer_size,
                             const std::size_t max_payload_size)
    : id_(id),
      socket_(std::move(socket)),
      recv_buffer_size_(recv_buffer_size),
      max_payload_size_(max_payload_size),
      frame_reader_(max_payload_size) {
    recv_buffer_.resize(recv_buffer_size_);
    recv_operation_.type = IoOpType::Recv;
}

ClientSession::~ClientSession() { close(); }

void ClientSession::attach(TaskPoster poster,
                           std::function<void(std::uint64_t, protocol::Packet)> on_packet,
                           DisconnectCallback on_disconnect) {
    poster_ = std::move(poster);
    on_packet_ = std::move(on_packet);
    on_disconnect_ = std::move(on_disconnect);
    active_.store(true, std::memory_order_release);
    disconnecting_.store(false, std::memory_order_release);
}

void ClientSession::bind_iocp(IocpPort* port) {
    iocp_ = port;
}

void ClientSession::start_io() {
    if (poster_) {
        poster_([self = shared_from_this()]() { self->post_receive(); });
    } else {
        post_receive();
    }
}

void ClientSession::close() {
    disconnecting_.store(true, std::memory_order_release);
    active_.store(false, std::memory_order_release);
    socket_.close();

    std::lock_guard lock(send_mutex_);
    outbound_queue_.clear();
    send_operation_.reset();
    recv_posted_.store(false, std::memory_order_release);
    send_in_progress_.store(false, std::memory_order_release);
}

bool ClientSession::send_packet(const protocol::Packet& packet) {
    return send_frame(protocol::Serializer::serialize(packet));
}

bool ClientSession::send_frame(std::vector<std::uint8_t> frame) {
    if (!active_.load(std::memory_order_acquire) || frame.empty()) {
        return false;
    }

    {
        std::lock_guard lock(send_mutex_);
        outbound_queue_.push_back(std::move(frame));
    }

    try_start_send();
    return true;
}

void ClientSession::try_start_send() {
    if (!active_.load(std::memory_order_acquire) || !iocp_ || !socket_.valid()) {
        return;
    }

    std::lock_guard lock(send_mutex_);

    if (send_in_progress_.load(std::memory_order_acquire)) {
        return;
    }

    if (!send_operation_ && outbound_queue_.empty()) {
        return;
    }

    if (!send_operation_) {
        send_operation_ = std::make_unique<IoOperation>();
        send_operation_->type = IoOpType::Send;
        send_operation_->storage = std::move(outbound_queue_.front());
        outbound_queue_.pop_front();
        send_operation_->bytes_transferred = 0;
    }

    if (!continue_send_locked()) {
        send_operation_.reset();
        send_in_progress_.store(false, std::memory_order_release);
    }
}

bool ClientSession::continue_send_locked() {
    if (!send_operation_ || !socket_.valid()) {
        return true;
    }

    const std::size_t total_size = send_operation_->storage.size();
    const std::size_t already_sent = send_operation_->bytes_transferred;

    if (already_sent >= total_size) {
        send_operation_.reset();
        send_in_progress_.store(false, std::memory_order_release);

        if (!outbound_queue_.empty()) {
            send_operation_ = std::make_unique<IoOperation>();
            send_operation_->type = IoOpType::Send;
            send_operation_->storage = std::move(outbound_queue_.front());
            outbound_queue_.pop_front();
            send_operation_->bytes_transferred = 0;
            return continue_send_locked();
        }

        return true;
    }

    send_operation_->buffer.buf =
        reinterpret_cast<CHAR*>(send_operation_->storage.data() + already_sent);
    send_operation_->buffer.len = static_cast<ULONG>(total_size - already_sent);

    std::memset(&send_operation_->overlapped, 0, sizeof(OVERLAPPED));

    DWORD bytes_sent = 0;
    const int result = ::WSASend(socket_.get(),
                                 &send_operation_->buffer,
                                 1,
                                 &bytes_sent,
                                 0,
                                 &send_operation_->overlapped,
                                 nullptr);

    if (result == SOCKET_ERROR) {
        const int err = WSAGetLastError();
        if (err == WSA_IO_PENDING) {
            send_in_progress_.store(true, std::memory_order_release);
            return true;
        }
        handle_disconnect("WSASend failed");
        return false;
    }

    send_operation_->bytes_transferred += static_cast<std::size_t>(bytes_sent);

    if (send_operation_->bytes_transferred >= total_size) {
        send_operation_.reset();
        send_in_progress_.store(false, std::memory_order_release);

        if (!outbound_queue_.empty()) {
            send_operation_ = std::make_unique<IoOperation>();
            send_operation_->type = IoOpType::Send;
            send_operation_->storage = std::move(outbound_queue_.front());
            outbound_queue_.pop_front();
            send_operation_->bytes_transferred = 0;
            return continue_send_locked();
        }

        return true;
    }

    if (result == 0) {
        return continue_send_locked();
    }

    send_in_progress_.store(true, std::memory_order_release);
    return true;
}

void ClientSession::post_receive() {
    if (!active_.load(std::memory_order_acquire) || !iocp_ || !socket_.valid()) {
        return;
    }

    bool expected = false;
    if (!recv_posted_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }

    std::memset(&recv_operation_.overlapped, 0, sizeof(OVERLAPPED));
    recv_operation_.type = IoOpType::Recv;
    recv_operation_.buffer.buf = recv_buffer_.data();
    recv_operation_.buffer.len = static_cast<ULONG>(recv_buffer_.size());

    DWORD bytes_received = 0;
    DWORD flags = 0;

    const int result = ::WSARecv(socket_.get(),
                                 &recv_operation_.buffer,
                                 1,
                                 &bytes_received,
                                 &flags,
                                 &recv_operation_.overlapped,
                                 nullptr);

    if (result == 0) {
        // Completion is also queued to the IOCP; handle it there only (avoid double-dispatch).
        return;
    }

    if (result == SOCKET_ERROR) {
        const int err = WSAGetLastError();
        if (err != WSA_IO_PENDING) {
            recv_posted_.store(false, std::memory_order_release);
            handle_disconnect("WSARecv failed");
        }
        return;
    }

    recv_posted_.store(false, std::memory_order_release);
    handle_disconnect("WSARecv returned unexpected value");
}

void ClientSession::on_io_complete(IoOperation* operation,
                                   const DWORD bytes_transferred,
                                   const bool success) {
    if (!operation) {
        return;
    }

    if (operation->type == IoOpType::Recv) {
        handle_receive(bytes_transferred, success);
        return;
    }

    if (operation->type == IoOpType::Send) {
        handle_send(bytes_transferred, success);
    }
}

void ClientSession::handle_receive(const DWORD bytes_transferred, const bool success) {
    recv_posted_.store(false, std::memory_order_release);

    if (!active_.load(std::memory_order_acquire) ||
        disconnecting_.load(std::memory_order_acquire)) {
        return;
    }

    if (!success || bytes_transferred == 0) {
        handle_disconnect(success ? "peer closed" : "recv failed");
        return;
    }

    frame_reader_.append(recv_buffer_.data(), bytes_transferred);
    dispatch_packets();
    post_receive();
}

void ClientSession::handle_send(const DWORD bytes_transferred, const bool success) {
    send_in_progress_.store(false, std::memory_order_release);

    if (!active_.load(std::memory_order_acquire) ||
        disconnecting_.load(std::memory_order_acquire)) {
        return;
    }

    if (!success) {
        send_operation_.reset();
        handle_disconnect("send failed");
        return;
    }

    std::lock_guard lock(send_mutex_);
    if (send_operation_) {
        send_operation_->bytes_transferred += static_cast<std::size_t>(bytes_transferred);
    }

    if (!continue_send_locked()) {
        send_operation_.reset();
    }
}

void ClientSession::dispatch_packets() {
    while (true) {
        auto packet = frame_reader_.try_pop_packet();
        if (!packet.has_value()) {
            break;
        }

        if (poster_ && on_packet_) {
            const std::uint64_t client_id = id_;
            poster_([self = shared_from_this(),
                     client_id,
                     packet = std::move(*packet)]() mutable {
                if (self->active_.load(std::memory_order_acquire) && self->on_packet_) {
                    self->on_packet_(client_id, std::move(packet));
                }
            });
        }
    }
}

void ClientSession::handle_disconnect(const char* reason) {
    if (disconnecting_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    utils::Logger::info(std::format("Client {} disconnected ({})", id_, reason));
    active_.store(false, std::memory_order_release);
    socket_.close();

    if (poster_ && on_disconnect_) {
        const std::uint64_t client_id = id_;
        poster_([self = shared_from_this(), client_id]() {
            if (self->on_disconnect_) {
                self->on_disconnect_(client_id);
            }
        });
    }
}

}  // namespace network
