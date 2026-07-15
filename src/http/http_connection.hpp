#pragma once

#include "http/http_parser.hpp"
#include "http/http_response.hpp"
#include "network/iocp/io_operation.hpp"
#include "network/iocp/iocp_port.hpp"
#include "network/socket.hpp"
#include "protocol/frame_reader.hpp"
#include "protocol/packet.hpp"
#include "websocket/websocket_parser.hpp"
#include "websocket/websocket_types.hpp"

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace http {

enum class ConnectionMode : std::uint8_t {
    Http = 0,
    WebSocket,
};

class HttpConnection : public std::enable_shared_from_this<HttpConnection> {
public:
    HttpConnection(std::uint64_t id,
                   network::Socket socket,
                   std::size_t recv_buffer_size,
                   std::size_t max_header_bytes,
                   std::size_t max_body_bytes,
                   std::size_t max_ws_frame_bytes,
                   std::size_t max_protocol_payload);

    ~HttpConnection();

    HttpConnection(const HttpConnection&) = delete;
    HttpConnection& operator=(const HttpConnection&) = delete;

    void attach(std::function<void(std::uint64_t, HttpRequest)> on_request,
                std::function<void(std::uint64_t)> on_close,
                std::function<void(std::uint64_t)> on_websocket_open,
                std::function<void(std::uint64_t, websocket::Opcode, std::vector<std::uint8_t>)>
                    on_websocket_message,
                std::function<void(std::uint64_t, protocol::Packet)> on_protocol_packet);

    void bind_iocp(network::IocpPort* port);
    void start_io();
    void close();

    void on_io_complete(network::IoOperation* operation,
                        DWORD bytes_transferred,
                        bool success);

    [[nodiscard]] bool queue_response(HttpResponse response, bool close_when_done);
    [[nodiscard]] bool queue_upgrade(HttpResponse response);
    [[nodiscard]] bool send_ws_text(std::string_view text);
    [[nodiscard]] bool send_ws_binary(std::span<const std::uint8_t> payload);
    [[nodiscard]] bool send_ws_packet(const protocol::Packet& packet);
    [[nodiscard]] ConnectionMode mode() const { return mode_; }
    [[nodiscard]] bool is_websocket() const { return mode_ == ConnectionMode::WebSocket; }
    [[nodiscard]] std::uint64_t id() const { return id_; }
    [[nodiscard]] SOCKET socket_handle() const { return socket_.get(); }
    [[nodiscard]] bool active() const { return active_.load(std::memory_order_acquire); }

private:
    void post_receive();
    void handle_receive(DWORD bytes_transferred, bool success);
    void handle_send(DWORD bytes_transferred, bool success);
    void try_start_send();
    bool continue_send_locked();
    bool queue_outbound(std::vector<std::uint8_t> bytes, bool close_when_done);
    void dispatch_http_requests();
    void dispatch_websocket_frames();
    void dispatch_protocol_frames();
    void activate_websocket();
    void finish_send_if_idle();
    void handle_disconnect(const char* reason);

    std::uint64_t id_;
    network::Socket socket_;
    std::size_t recv_buffer_size_;
    ConnectionMode mode_{ConnectionMode::Http};

    network::IocpPort* iocp_{nullptr};
    network::IoOperation recv_operation_{};
    std::unique_ptr<network::IoOperation> send_operation_;

    HttpParser http_parser_;
    websocket::WebSocketParser ws_parser_;
    protocol::FrameReader protocol_reader_;
    std::vector<char> recv_buffer_;

    mutable std::mutex send_mutex_;
    std::deque<std::vector<std::uint8_t>> outbound_queue_;
    bool close_after_send_{true};
    bool upgrade_pending_{false};

    std::function<void(std::uint64_t, HttpRequest)> on_request_;
    std::function<void(std::uint64_t)> on_close_;
    std::function<void(std::uint64_t)> on_websocket_open_;
    std::function<void(std::uint64_t, websocket::Opcode, std::vector<std::uint8_t>)>
        on_websocket_message_;
    std::function<void(std::uint64_t, protocol::Packet)> on_protocol_packet_;

    std::atomic<bool> active_{false};
    std::atomic<bool> disconnecting_{false};
    std::atomic<bool> recv_posted_{false};
    std::atomic<bool> send_in_progress_{false};
};

}  // namespace http
