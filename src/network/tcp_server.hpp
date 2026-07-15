#pragma once

#include "core/server_config.hpp"
#include "media/file_transfer_manager.hpp"
#include "media/stream_manager.hpp"
#include "network/client_registry.hpp"
#include "network/iocp/iocp_port.hpp"
#include "network/socket.hpp"
#include "protocol/packet.hpp"
#include "threading/strand.hpp"
#include "threading/thread_pool.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace network {

class TcpServer {
public:
    explicit TcpServer(core::ServerConfig config);
    ~TcpServer();

    TcpServer(const TcpServer&) = delete;
    TcpServer& operator=(const TcpServer&) = delete;

    void start();
    void stop();
    [[nodiscard]] bool running() const { return running_.load(std::memory_order_acquire); }

    using WebSocketTextBridge = std::function<void(std::string_view formatted_message)>;
    using WebSocketPacketBridge = std::function<void(const protocol::Packet& packet)>;

    void set_websocket_text_bridge(WebSocketTextBridge bridge);
    void set_websocket_packet_bridge(WebSocketPacketBridge bridge);
    void fanout_packet_to_tcp_clients(const protocol::Packet& packet);

private:
    void accept_loop();
    void on_iocp_completion(ULONG_PTR completion_key,
                            IoOperation* operation,
                            DWORD bytes_transferred,
                            bool success);
    void register_client(std::shared_ptr<ClientSession> session,
                         const char* ip,
                         std::uint16_t port);
    void on_client_packet(std::uint64_t client_id, protocol::Packet packet);
    void on_client_disconnect(std::uint64_t client_id);
    void send_to_client(std::uint64_t client_id, const protocol::Packet& packet);
    void relay_broadcast(std::uint64_t source_id, protocol::Packet relay);
    void handle_file_packet(std::uint64_t client_id, protocol::Packet packet);
    void handle_stream_packet(std::uint64_t client_id, protocol::Packet packet);
    void post_to_client(std::uint64_t client_id, std::function<void()> task);
    void remove_client_strand(std::uint64_t client_id);
    bool configure_listen_socket();
    bool set_tcp_nodelay(SOCKET socket) const;
    [[nodiscard]] SOCKET create_overlapped_socket() const;

    core::ServerConfig config_;
    ClientRegistry registry_;
    media::FileTransferManager file_transfers_;
    media::StreamManager stream_relay_;
    threading::ThreadPool worker_pool_;
    IocpPort iocp_port_;
    Socket listen_socket_;

    mutable std::mutex strands_mutex_;
    std::unordered_map<std::uint64_t, std::unique_ptr<threading::Strand>> strands_;

    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<std::uint64_t> next_client_id_{1};

    std::thread accept_thread_;
    WebSocketTextBridge websocket_text_bridge_;
    WebSocketPacketBridge websocket_packet_bridge_;
};

}  // namespace network
