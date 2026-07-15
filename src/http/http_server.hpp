#pragma once

#include "core/server_config.hpp"
#include "http/http_connection.hpp"
#include "media/file_transfer_manager.hpp"
#include "media/stream_manager.hpp"
#include "http/http_request.hpp"
#include "http/static_file_handler.hpp"
#include "network/iocp/iocp_port.hpp"
#include "network/socket.hpp"
#include "protocol/packet.hpp"
#include "threading/strand.hpp"
#include "threading/thread_pool.hpp"
#include "websocket/websocket_types.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace http {

class HttpServer {
public:
    explicit HttpServer(core::ServerConfig config);
    ~HttpServer();

    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;

    void start();
    void stop();
    [[nodiscard]] bool running() const { return running_.load(std::memory_order_acquire); }

    void send_error(std::uint64_t connection_id, HttpStatus status, std::string_view message);

    using TcpPacketBridge = std::function<void(const protocol::Packet& broadcast_packet)>;
    void set_tcp_packet_bridge(TcpPacketBridge bridge);
    void fanout_text_to_websocket_clients(std::uint64_t exclude_id, std::string_view message);
    void fanout_packet_to_websocket_clients(std::uint64_t exclude_id, const protocol::Packet& packet);

private:
    void accept_loop();
    void on_iocp_completion(ULONG_PTR completion_key,
                              network::IoOperation* operation,
                              DWORD bytes_transferred,
                              bool success);
    void register_connection(std::shared_ptr<HttpConnection> connection,
                             const char* ip,
                             std::uint16_t port);
    void on_http_request(std::uint64_t connection_id, HttpRequest request);
    void on_websocket_open(std::uint64_t connection_id);
    void on_websocket_message(std::uint64_t connection_id,
                              websocket::Opcode opcode,
                              std::vector<std::uint8_t> payload);
    void on_websocket_protocol_packet(std::uint64_t connection_id, protocol::Packet packet);
    void handle_file_packet(std::uint64_t connection_id, protocol::Packet packet);
    void handle_stream_packet(std::uint64_t connection_id, protocol::Packet packet);
    void send_ws_error(std::uint64_t connection_id, std::string_view message);
    void notify_file_upload_complete(std::uint64_t connection_id, std::uint64_t transfer_id);
    void relay_from_websocket(std::uint64_t source_id, protocol::Packet relay);
    void on_connection_close(std::uint64_t connection_id);
    void remove_connection(std::uint64_t connection_id);
    void post_to_connection(std::uint64_t connection_id, std::function<void()> task);
    void remove_connection_strand(std::uint64_t connection_id);
    void register_websocket_client(std::uint64_t connection_id);
    void unregister_websocket_client(std::uint64_t connection_id);
    [[nodiscard]] bool try_websocket_upgrade(std::uint64_t connection_id, const HttpRequest& request);
    [[nodiscard]] std::shared_ptr<HttpConnection> get_connection(std::uint64_t connection_id);
    [[nodiscard]] HttpResponse route_request(const HttpRequest& request) const;
    [[nodiscard]] bool should_close_after_response(const HttpRequest& request,
                                                   const HttpResponse& response) const;
    bool configure_listen_socket();
    bool set_tcp_nodelay(SOCKET socket) const;
    [[nodiscard]] SOCKET create_overlapped_socket() const;

    core::ServerConfig config_;
    media::FileTransferManager file_transfers_;
    media::StreamManager stream_relay_;
    StaticFileHandler static_files_;
    threading::ThreadPool worker_pool_;
    network::IocpPort iocp_port_;
    network::Socket listen_socket_;

    mutable std::mutex connections_mutex_;
    std::unordered_map<std::uint64_t, std::shared_ptr<HttpConnection>> connections_;

    mutable std::mutex strands_mutex_;
    std::unordered_map<std::uint64_t, std::unique_ptr<threading::Strand>> strands_;

    mutable std::mutex websocket_mutex_;
    std::unordered_set<std::uint64_t> websocket_clients_;

    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<std::uint64_t> next_connection_id_{1};

    std::thread accept_thread_;
    TcpPacketBridge tcp_packet_bridge_;
};

}  // namespace http
