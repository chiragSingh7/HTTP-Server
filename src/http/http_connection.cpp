#include "http/http_connection.hpp"

#include "network/iocp/iocp_port.hpp"
#include "protocol/serializer.hpp"
#include "utils/logger.hpp"
#include "websocket/websocket_frame.hpp"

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

namespace http {

HttpConnection::HttpConnection(const std::uint64_t id,
                               network::Socket socket,
                               const std::size_t recv_buffer_size,
                               const std::size_t max_header_bytes,
                               const std::size_t max_body_bytes,
                               const std::size_t max_ws_frame_bytes,
                               const std::size_t max_protocol_payload)
    : id_(id),
      socket_(std::move(socket)),
      recv_buffer_size_(recv_buffer_size),
      http_parser_(max_header_bytes, max_body_bytes),
      ws_parser_(max_ws_frame_bytes),
      protocol_reader_(max_protocol_payload) {
    recv_buffer_.resize(recv_buffer_size_);
    recv_operation_.type = network::IoOpType::Recv;
}

HttpConnection::~HttpConnection() { close(); }

void HttpConnection::attach(std::function<void(std::uint64_t, HttpRequest)> on_request,
                            std::function<void(std::uint64_t)> on_close,
                            std::function<void(std::uint64_t)> on_websocket_open,
                            std::function<void(std::uint64_t,
                                               websocket::Opcode,
                                               std::vector<std::uint8_t>)> on_websocket_message,
                            std::function<void(std::uint64_t, protocol::Packet)> on_protocol_packet) {
    on_request_ = std::move(on_request);
    on_close_ = std::move(on_close);
    on_websocket_open_ = std::move(on_websocket_open);
    on_websocket_message_ = std::move(on_websocket_message);
    on_protocol_packet_ = std::move(on_protocol_packet);
    active_.store(true, std::memory_order_release);
    disconnecting_.store(false, std::memory_order_release);
}

void HttpConnection::bind_iocp(network::IocpPort* port) {
    iocp_ = port;
}

void HttpConnection::start_io() {
    post_receive();
}

void HttpConnection::close() {
    disconnecting_.store(true, std::memory_order_release);
    active_.store(false, std::memory_order_release);
    socket_.close();

    std::lock_guard lock(send_mutex_);
    outbound_queue_.clear();
    send_operation_.reset();
    recv_posted_.store(false, std::memory_order_release);
    send_in_progress_.store(false, std::memory_order_release);
}

bool HttpConnection::queue_outbound(std::vector<std::uint8_t> bytes, const bool close_when_done) {
    if (!active_.load(std::memory_order_acquire) || bytes.empty()) {
        return false;
    }

    close_after_send_ = close_when_done;

    {
        std::lock_guard lock(send_mutex_);
        outbound_queue_.push_back(std::move(bytes));
    }

    try_start_send();
    return true;
}

bool HttpConnection::queue_response(HttpResponse response, const bool close_when_done) {
    return queue_outbound(response.serialize(), close_when_done);
}

bool HttpConnection::queue_upgrade(HttpResponse response) {
    upgrade_pending_ = true;
    close_after_send_ = false;
    return queue_outbound(response.serialize(), false);
}

bool HttpConnection::send_ws_text(const std::string_view text) {
    if (mode_ != ConnectionMode::WebSocket) {
        return false;
    }
    return queue_outbound(websocket::encode_server_text(text), false);
}

bool HttpConnection::send_ws_binary(const std::span<const std::uint8_t> payload) {
    if (mode_ != ConnectionMode::WebSocket) {
        return false;
    }
    return queue_outbound(websocket::encode_server_frame(websocket::Opcode::Binary, payload), false);
}

bool HttpConnection::send_ws_packet(const protocol::Packet& packet) {
    return send_ws_binary(protocol::Serializer::serialize(packet));
}

void HttpConnection::try_start_send() {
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
        send_operation_ = std::make_unique<network::IoOperation>();
        send_operation_->type = network::IoOpType::Send;
        send_operation_->storage = std::move(outbound_queue_.front());
        outbound_queue_.pop_front();
        send_operation_->bytes_transferred = 0;
    }

    if (!continue_send_locked()) {
        send_operation_.reset();
        send_in_progress_.store(false, std::memory_order_release);
    }
}

bool HttpConnection::continue_send_locked() {
    if (!send_operation_ || !socket_.valid()) {
        return true;
    }

    const std::size_t total_size = send_operation_->storage.size();
    const std::size_t already_sent = send_operation_->bytes_transferred;

    if (already_sent >= total_size) {
        send_operation_.reset();
        send_in_progress_.store(false, std::memory_order_release);

        if (!outbound_queue_.empty()) {
            send_operation_ = std::make_unique<network::IoOperation>();
            send_operation_->type = network::IoOpType::Send;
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
            send_operation_ = std::make_unique<network::IoOperation>();
            send_operation_->type = network::IoOpType::Send;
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

void HttpConnection::post_receive() {
    if (!active_.load(std::memory_order_acquire) || !iocp_ || !socket_.valid()) {
        return;
    }

    bool expected = false;
    if (!recv_posted_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }

    std::memset(&recv_operation_.overlapped, 0, sizeof(OVERLAPPED));
    recv_operation_.type = network::IoOpType::Recv;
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

void HttpConnection::on_io_complete(network::IoOperation* operation,
                                    const DWORD bytes_transferred,
                                    const bool success) {
    if (!operation) {
        return;
    }

    if (operation->type == network::IoOpType::Recv) {
        handle_receive(bytes_transferred, success);
        return;
    }

    if (operation->type == network::IoOpType::Send) {
        handle_send(bytes_transferred, success);
    }
}

void HttpConnection::handle_receive(const DWORD bytes_transferred, const bool success) {
    recv_posted_.store(false, std::memory_order_release);

    if (!active_.load(std::memory_order_acquire) ||
        disconnecting_.load(std::memory_order_acquire)) {
        return;
    }

    if (!success || bytes_transferred == 0) {
        handle_disconnect(success ? "peer closed" : "recv failed");
        return;
    }

    if (mode_ == ConnectionMode::WebSocket) {
        const auto result = ws_parser_.feed(recv_buffer_.data(), bytes_transferred);
        if (result == websocket::WsParseResult::Error) {
            queue_outbound(websocket::encode_server_close(1002, ws_parser_.error_message()), true);
            return;
        }
        dispatch_websocket_frames();
    } else {
        const auto result = http_parser_.feed(recv_buffer_.data(), bytes_transferred);
        if (result == ParseResult::Error) {
            queue_response(HttpResponse::make_error(HttpStatus::BadRequest, http_parser_.error_message()),
                           true);
            return;
        }
        dispatch_http_requests();
    }

    if (!send_in_progress_.load(std::memory_order_acquire)) {
        std::lock_guard lock(send_mutex_);
        if (outbound_queue_.empty() && !send_operation_) {
            post_receive();
        }
    }
}

void HttpConnection::dispatch_http_requests() {
    while (auto request = http_parser_.take_request()) {
        if (on_request_) {
            on_request_(id_, std::move(*request));
        }
    }
}

void HttpConnection::dispatch_protocol_frames() {
    while (auto packet = protocol_reader_.try_pop_packet()) {
        if (on_protocol_packet_) {
            on_protocol_packet_(id_, std::move(*packet));
        }
    }
}

void HttpConnection::activate_websocket() {
    mode_ = ConnectionMode::WebSocket;
    upgrade_pending_ = false;
    http_parser_.reset();

    utils::Logger::info(std::format("HTTP client {} upgraded to WebSocket", id_));

    if (on_websocket_open_) {
        on_websocket_open_(id_);
    }

    post_receive();
}

void HttpConnection::dispatch_websocket_frames() {
    while (auto frame = ws_parser_.take_frame()) {
        switch (frame->opcode) {
            case websocket::Opcode::Ping: {
                queue_outbound(websocket::encode_server_pong(frame->payload), false);
                break;
            }
            case websocket::Opcode::Pong:
                break;
            case websocket::Opcode::Close:
                queue_outbound(websocket::encode_server_close(), true);
                return;
            case websocket::Opcode::Text:
                if (on_websocket_message_) {
                    on_websocket_message_(id_, frame->opcode, std::move(frame->payload));
                }
                break;
            case websocket::Opcode::Binary: {
                const std::vector<std::uint8_t> payload = std::move(frame->payload);
                protocol_reader_.append(reinterpret_cast<const char*>(payload.data()), payload.size());
                dispatch_protocol_frames();
                if (on_websocket_message_) {
                    on_websocket_message_(id_, websocket::Opcode::Binary, payload);
                }
                break;
            }
            default:
                queue_outbound(websocket::encode_server_close(1003, "Unsupported opcode"), true);
                return;
        }
    }
}

void HttpConnection::finish_send_if_idle() {
    std::lock_guard lock(send_mutex_);
    const bool idle = !send_operation_ && outbound_queue_.empty() &&
                      !send_in_progress_.load(std::memory_order_acquire);
    if (!idle) {
        return;
    }

    if (upgrade_pending_) {
        activate_websocket();
        return;
    }

    if (close_after_send_) {
        handle_disconnect("response sent");
        return;
    }

    post_receive();
}

void HttpConnection::handle_send(const DWORD bytes_transferred, const bool success) {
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

    {
        std::lock_guard lock(send_mutex_);
        if (send_operation_) {
            send_operation_->bytes_transferred += static_cast<std::size_t>(bytes_transferred);
        }

        if (!continue_send_locked()) {
            send_operation_.reset();
        }
    }

    finish_send_if_idle();
}

void HttpConnection::handle_disconnect(const char* reason) {
    if (disconnecting_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    utils::Logger::info(std::format("HTTP client {} disconnected ({})", id_, reason));
    active_.store(false, std::memory_order_release);
    socket_.close();

    if (on_close_) {
        on_close_(id_);
    }
}

}  // namespace http
