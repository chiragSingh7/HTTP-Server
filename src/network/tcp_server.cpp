#include "network/tcp_server.hpp"

#include "core/relay_bridge.hpp"
#include "network/socket_utils.hpp"
#include "protocol/packet_types.hpp"
#include "utils/logger.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>
#include <ws2tcpip.h>

#include <format>
#include <utility>

namespace network {

TcpServer::TcpServer(core::ServerConfig config)
    : config_(std::move(config)),
      file_transfers_(config_.max_file_size, config_.max_chunk_size),
      stream_relay_(config_.max_chunk_size, config_.max_streams_per_client),
      worker_pool_(config_.worker_thread_count) {}

TcpServer::~TcpServer() { stop(); }

void TcpServer::start() {
    if (running_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    stop_requested_.store(false, std::memory_order_release);
    worker_pool_.start();

    const auto handler = [this](const ULONG_PTR completion_key,
                                IoOperation* operation,
                                const DWORD bytes_transferred,
                                const bool success) {
        on_iocp_completion(completion_key, operation, bytes_transferred, success);
    };

    if (!iocp_port_.create(config_.iocp_worker_count, handler)) {
        worker_pool_.stop();
        running_.store(false, std::memory_order_release);
        throw std::runtime_error("Failed to create IOCP port");
    }

    if (!configure_listen_socket()) {
        iocp_port_.shutdown();
        worker_pool_.stop();
        running_.store(false, std::memory_order_release);
        throw std::runtime_error("Failed to configure listen socket");
    }

    accept_thread_ = std::thread([this] { accept_loop(); });

    utils::Logger::info(
        std::format("TCP server listening on {}:{} (IOCP workers: {}, app workers: {})",
                    config_.bind_address,
                    config_.port,
                    iocp_port_.worker_count(),
                    worker_pool_.worker_count()));
}

void TcpServer::set_websocket_text_bridge(WebSocketTextBridge bridge) {
    websocket_text_bridge_ = std::move(bridge);
}

void TcpServer::set_websocket_packet_bridge(WebSocketPacketBridge bridge) {
    websocket_packet_bridge_ = std::move(bridge);
}

void TcpServer::fanout_packet_to_tcp_clients(const protocol::Packet& packet) {
    worker_pool_.submit([this, packet]() { registry_.broadcast_packet(packet, 0); });
}

void TcpServer::relay_broadcast(const std::uint64_t source_id, protocol::Packet relay) {
    worker_pool_.submit([this, source_id, relay = std::move(relay)]() mutable {
        registry_.broadcast_packet(relay, source_id);
        if (websocket_packet_bridge_ && core::is_broadcast_packet(relay.type())) {
            websocket_packet_bridge_(relay);
        }
    });
}

void TcpServer::stop() {
    stop_requested_.store(true, std::memory_order_release);
    listen_socket_.close();

    const auto sessions = registry_.snapshot();
    for (const auto& session : sessions) {
        if (session) {
            session->close();
        }
    }

    if (accept_thread_.joinable()) {
        accept_thread_.join();
    }

    iocp_port_.shutdown();
    worker_pool_.stop();

    {
        std::lock_guard lock(strands_mutex_);
        strands_.clear();
    }

    running_.store(false, std::memory_order_release);
    utils::Logger::info("TCP server stopped");
}

void TcpServer::on_iocp_completion(const ULONG_PTR completion_key,
                                   IoOperation* operation,
                                   const DWORD bytes_transferred,
                                   const bool success) {
    auto* raw_session = reinterpret_cast<ClientSession*>(completion_key);
    if (raw_session == nullptr || operation == nullptr) {
        return;
    }

    const std::uint64_t client_id = raw_session->id();
    const auto session = registry_.get(client_id);
    if (!session) {
        return;
    }

    post_to_client(client_id,
                   [session, operation, bytes_transferred, success]() {
                       session->on_io_complete(operation, bytes_transferred, success);
                   });
}

void TcpServer::post_to_client(const std::uint64_t client_id, std::function<void()> task) {
    std::lock_guard lock(strands_mutex_);
    const auto it = strands_.find(client_id);
    if (it != strands_.end() && it->second) {
        it->second->post(std::move(task));
        return;
    }
    worker_pool_.submit(std::move(task));
}

void TcpServer::remove_client_strand(const std::uint64_t client_id) {
    std::lock_guard lock(strands_mutex_);
    strands_.erase(client_id);
}

SOCKET TcpServer::create_overlapped_socket() const {
    return ::WSASocketW(AF_INET,
                        SOCK_STREAM,
                        IPPROTO_TCP,
                        nullptr,
                        0,
                        WSA_FLAG_OVERLAPPED);
}

bool TcpServer::configure_listen_socket() {
    listen_socket_.reset(create_overlapped_socket());
    if (!listen_socket_.valid()) {
        utils::Logger::error("WSASocket() failed");
        return false;
    }

    int reuse = 1;
    if (::setsockopt(listen_socket_.get(),
                     SOL_SOCKET,
                     SO_REUSEADDR,
                     reinterpret_cast<const char*>(&reuse),
                     sizeof(reuse)) == SOCKET_ERROR) {
        utils::Logger::warn("setsockopt(SO_REUSEADDR) failed");
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(config_.port);

    if (InetPtonA(AF_INET, config_.bind_address.c_str(), &addr.sin_addr) != 1) {
        utils::Logger::error(std::format("Invalid bind address: {}", config_.bind_address));
        return false;
    }

    if (::bind(listen_socket_.get(),
               reinterpret_cast<sockaddr*>(&addr),
               sizeof(addr)) == SOCKET_ERROR) {
        utils::Logger::error(std::format("bind() failed: {}", WSAGetLastError()));
        return false;
    }

    if (::listen(listen_socket_.get(), config_.listen_backlog) == SOCKET_ERROR) {
        utils::Logger::error(std::format("listen() failed: {}", WSAGetLastError()));
        return false;
    }

    return true;
}

bool TcpServer::set_tcp_nodelay(const SOCKET socket) const {
    if (!config_.tcp_nodelay) {
        return true;
    }

    int flag = 1;
    return ::setsockopt(socket,
                        IPPROTO_TCP,
                        TCP_NODELAY,
                        reinterpret_cast<const char*>(&flag),
                        sizeof(flag)) != SOCKET_ERROR;
}

void TcpServer::accept_loop() {
    while (!stop_requested_.load(std::memory_order_acquire)) {
        sockaddr_in client_addr{};
        int client_len = sizeof(client_addr);

        SOCKET client_socket =
            ::accept(listen_socket_.get(),
                     reinterpret_cast<sockaddr*>(&client_addr),
                     &client_len);

        if (client_socket == INVALID_SOCKET) {
            if (!stop_requested_.load(std::memory_order_acquire)) {
                utils::Logger::warn(
                    std::format("accept() failed: {}", WSAGetLastError()));
            }
            continue;
        }

        if (!set_tcp_nodelay(client_socket)) {
            utils::Logger::warn("setsockopt(TCP_NODELAY) failed for client socket");
        }

        const std::uint64_t client_id =
            next_client_id_.fetch_add(1, std::memory_order_relaxed);

        char ip_buffer[INET_ADDRSTRLEN]{};
        InetNtopA(AF_INET, &client_addr.sin_addr, ip_buffer, sizeof(ip_buffer));

        auto session = std::make_shared<ClientSession>(client_id,
                                                     Socket(client_socket),
                                                     config_.recv_buffer_size,
                                                     config_.max_payload_size);

        register_client(session, ip_buffer, ntohs(client_addr.sin_port));
    }
}

void TcpServer::register_client(std::shared_ptr<ClientSession> session,
                                const char* ip,
                                const std::uint16_t port) {
    if (!session) {
        return;
    }

    const std::uint64_t client_id = session->id();

    if (!iocp_port_.associate(session->socket_handle(),
                              reinterpret_cast<ULONG_PTR>(session.get()))) {
        utils::Logger::error(
            std::format("Failed to associate client {} with IOCP", client_id));
        session->close();
        return;
    }

    {
        std::lock_guard lock(strands_mutex_);
        strands_[client_id] = std::make_unique<threading::Strand>(worker_pool_);
    }

    if (!registry_.add(session)) {
        utils::Logger::error(std::format("Failed to register client {}", client_id));
        remove_client_strand(client_id);
        session->close();
        return;
    }

    utils::Logger::info(std::format("Client {} connected from {}:{} (total: {})",
                                    client_id,
                                    ip,
                                    port,
                                    registry_.count()));

    session->bind_iocp(&iocp_port_);
    session->attach(
        [this, client_id](std::function<void()> task) {
            post_to_client(client_id, std::move(task));
        },
        [this](const std::uint64_t id, protocol::Packet packet) {
            on_client_packet(id, std::move(packet));
        },
        [this](const std::uint64_t id) {
            on_client_disconnect(id);
            remove_client_strand(id);
        });

    session->start_io();
}

void TcpServer::send_to_client(const std::uint64_t client_id, const protocol::Packet& packet) {
    const auto session = registry_.get(client_id);
    if (!session) {
        return;
    }
    if (!session->send_packet(packet)) {
        utils::Logger::warn(std::format("Failed to queue packet for client {}", client_id));
    }
}

void TcpServer::handle_stream_packet(const std::uint64_t client_id, protocol::Packet packet) {
    using protocol::PacketType;

    media::StreamRelayOutcome outcome;
    switch (packet.type()) {
        case PacketType::StreamStart:
            outcome = stream_relay_.on_start(client_id, std::move(packet));
            break;
        case PacketType::StreamChunk:
            outcome = stream_relay_.on_chunk(client_id, std::move(packet));
            break;
        case PacketType::StreamEnd:
            outcome = stream_relay_.on_end(client_id, std::move(packet));
            break;
        default:
            return;
    }

    if (outcome.result == media::StreamResult::Error) {
        utils::Logger::warn(
            std::format("Stream error from client {}: {}", client_id, outcome.error_message));
        send_to_client(client_id, protocol::Packet::make_error(outcome.error_message));
        return;
    }

    if (outcome.result == media::StreamResult::Relay && outcome.relay_packet.has_value()) {
        relay_broadcast(client_id, std::move(*outcome.relay_packet));
    }
}

void TcpServer::handle_file_packet(const std::uint64_t client_id, protocol::Packet packet) {
    using protocol::PacketType;

    media::FileRelayOutcome outcome;
    switch (packet.type()) {
        case PacketType::FileStart:
            outcome = file_transfers_.on_start(client_id, std::move(packet));
            break;
        case PacketType::FileChunk:
            outcome = file_transfers_.on_chunk(client_id, std::move(packet));
            break;
        case PacketType::FileEnd:
            outcome = file_transfers_.on_end(client_id, std::move(packet));
            break;
        default:
            return;
    }

    if (outcome.result == media::FileTransferResult::Error) {
        utils::Logger::warn(
            std::format("File transfer error from client {}: {}", client_id, outcome.error_message));
        send_to_client(client_id, protocol::Packet::make_error(outcome.error_message));
        return;
    }

    if (outcome.control_packet.has_value()) {
        send_to_client(client_id, *outcome.control_packet);
    }

    if (outcome.result == media::FileTransferResult::Relay && outcome.relay_packet.has_value()) {
        relay_broadcast(client_id, std::move(*outcome.relay_packet));
    }
}

void TcpServer::on_client_packet(const std::uint64_t client_id, protocol::Packet packet) {
    using protocol::PacketType;

    switch (packet.type()) {
        case PacketType::Ping:
            utils::Logger::info(std::format("Ping from client {}", client_id));
            send_to_client(client_id, protocol::Packet::make_pong());
            break;

        case PacketType::Text: {
            const std::string text = packet.payload_as_string();
            utils::Logger::info(std::format("Text from client {}: {}", client_id, text));

            const auto broadcast = protocol::Packet::make_broadcast_text(client_id, text);
            worker_pool_.submit([this, client_id, broadcast]() {
                registry_.broadcast_packet(broadcast, client_id);
            });

            if (websocket_text_bridge_) {
                websocket_text_bridge_(std::format("[tcp:{}] {}", client_id, text));
            }
            break;
        }

        case PacketType::FileStart:
        case PacketType::FileChunk:
        case PacketType::FileEnd:
            handle_file_packet(client_id, std::move(packet));
            break;

        case PacketType::StreamStart:
        case PacketType::StreamChunk:
        case PacketType::StreamEnd:
            handle_stream_packet(client_id, std::move(packet));
            break;

        default:
            utils::Logger::warn(
                std::format("Unsupported packet type {} from client {}",
                            static_cast<int>(packet.header().type),
                            client_id));
            send_to_client(client_id,
                           protocol::Packet::make_error("Unsupported packet type"));
            break;
    }
}

void TcpServer::on_client_disconnect(const std::uint64_t client_id) {
    file_transfers_.on_client_disconnect(client_id);
    stream_relay_.on_client_disconnect(client_id);
    registry_.remove(client_id);
    utils::Logger::info(
        std::format("Client {} removed (remaining: {})", client_id, registry_.count()));
}

}  // namespace network
