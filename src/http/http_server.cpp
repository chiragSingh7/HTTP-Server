#include "http/http_server.hpp"

#include "core/relay_bridge.hpp"
#include "protocol/file_payload.hpp"
#include "protocol/packet_types.hpp"
#include "protocol/serializer.hpp"
#include "utils/logger.hpp"
#include "websocket/websocket_frame.hpp"
#include "websocket/websocket_handshake.hpp"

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

namespace http {

HttpServer::HttpServer(core::ServerConfig config)
    : config_(std::move(config)),
      file_transfers_(config_.max_file_size, config_.max_chunk_size),
      stream_relay_(config_.max_chunk_size, config_.max_streams_per_client),
      static_files_(config_.http_document_root),
      worker_pool_(config_.http_worker_thread_count) {}

HttpServer::~HttpServer() { stop(); }

void HttpServer::set_tcp_packet_bridge(TcpPacketBridge bridge) {
    tcp_packet_bridge_ = std::move(bridge);
}

void HttpServer::fanout_packet_to_websocket_clients(const std::uint64_t exclude_id,
                                                  const protocol::Packet& packet) {
    const auto frame = protocol::Serializer::serialize(packet);

    std::vector<std::uint64_t> targets;
    {
        std::lock_guard lock(websocket_mutex_);
        targets.reserve(websocket_clients_.size());
        for (const std::uint64_t client_id : websocket_clients_) {
            if (client_id != exclude_id) {
                targets.push_back(client_id);
            }
        }
    }

    for (const std::uint64_t client_id : targets) {
        post_to_connection(client_id, [this, client_id, frame]() {
            const auto connection = get_connection(client_id);
            if (connection && connection->is_websocket()) {
                (void)connection->send_ws_binary(frame);
            }
        });
    }
}

void HttpServer::relay_from_websocket(const std::uint64_t source_id, protocol::Packet relay) {
    fanout_packet_to_websocket_clients(source_id, relay);
    if (tcp_packet_bridge_ && core::is_broadcast_packet(relay.type())) {
        tcp_packet_bridge_(relay);
    }
}

void HttpServer::send_ws_error(const std::uint64_t connection_id, const std::string_view message) {
    post_to_connection(connection_id, [this, connection_id, message = std::string(message)]() {
        const auto connection = get_connection(connection_id);
        if (connection && connection->is_websocket()) {
            (void)connection->send_ws_packet(protocol::Packet::make_error(message));
        }
    });
}

void HttpServer::fanout_text_to_websocket_clients(const std::uint64_t exclude_id,
                                                const std::string_view message) {
    std::vector<std::uint64_t> targets;
    {
        std::lock_guard lock(websocket_mutex_);
        targets.reserve(websocket_clients_.size());
        for (const std::uint64_t client_id : websocket_clients_) {
            if (client_id != exclude_id) {
                targets.push_back(client_id);
            }
        }
    }

    for (const std::uint64_t client_id : targets) {
        post_to_connection(client_id, [this, client_id, message = std::string(message)]() {
            const auto connection = get_connection(client_id);
            if (connection && connection->is_websocket()) {
                (void)connection->send_ws_text(message);
            }
        });
    }
}

void HttpServer::start() {
    if (running_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    stop_requested_.store(false, std::memory_order_release);
    worker_pool_.start();

    const auto handler = [this](const ULONG_PTR completion_key,
                                network::IoOperation* operation,
                                const DWORD bytes_transferred,
                                const bool success) {
        on_iocp_completion(completion_key, operation, bytes_transferred, success);
    };

    if (!iocp_port_.create(config_.http_iocp_worker_count, handler)) {
        worker_pool_.stop();
        running_.store(false, std::memory_order_release);
        throw std::runtime_error("Failed to create HTTP IOCP port");
    }

    if (!configure_listen_socket()) {
        iocp_port_.shutdown();
        worker_pool_.stop();
        running_.store(false, std::memory_order_release);
        throw std::runtime_error("Failed to configure HTTP listen socket");
    }

    accept_thread_ = std::thread([this] { accept_loop(); });

    utils::Logger::info(
        std::format("HTTP server listening on {}:{} (doc root: {}, ws: {})",
                    config_.bind_address,
                    config_.http_port,
                    config_.http_document_root.string(),
                    config_.websocket_path));
}

void HttpServer::stop() {
    stop_requested_.store(true, std::memory_order_release);
    listen_socket_.close();

    std::vector<std::shared_ptr<HttpConnection>> snapshot;
    {
        std::lock_guard lock(connections_mutex_);
        snapshot.reserve(connections_.size());
        for (const auto& [_, connection] : connections_) {
            snapshot.push_back(connection);
        }
    }

    for (const auto& connection : snapshot) {
        if (connection) {
            connection->close();
        }
    }

    if (accept_thread_.joinable()) {
        accept_thread_.join();
    }

    iocp_port_.shutdown();
    worker_pool_.stop();

    {
        std::lock_guard lock(connections_mutex_);
        connections_.clear();
    }

    {
        std::lock_guard lock(strands_mutex_);
        strands_.clear();
    }

    {
        std::lock_guard lock(websocket_mutex_);
        websocket_clients_.clear();
    }

    running_.store(false, std::memory_order_release);
    utils::Logger::info("HTTP server stopped");
}

void HttpServer::on_iocp_completion(const ULONG_PTR completion_key,
                                    network::IoOperation* operation,
                                    const DWORD bytes_transferred,
                                    const bool success) {
    auto* raw_connection = reinterpret_cast<HttpConnection*>(completion_key);
    if (raw_connection == nullptr || operation == nullptr) {
        return;
    }

    const std::uint64_t connection_id = raw_connection->id();
    const auto connection = get_connection(connection_id);
    if (!connection) {
        return;
    }

    post_to_connection(connection_id, [connection, operation, bytes_transferred, success]() {
        connection->on_io_complete(operation, bytes_transferred, success);
    });
}

void HttpServer::post_to_connection(const std::uint64_t connection_id, std::function<void()> task) {
    std::lock_guard lock(strands_mutex_);
    const auto it = strands_.find(connection_id);
    if (it != strands_.end() && it->second) {
        it->second->post(std::move(task));
        return;
    }
    worker_pool_.submit(std::move(task));
}

void HttpServer::remove_connection_strand(const std::uint64_t connection_id) {
    std::lock_guard lock(strands_mutex_);
    strands_.erase(connection_id);
}

std::shared_ptr<HttpConnection> HttpServer::get_connection(const std::uint64_t connection_id) {
    std::lock_guard lock(connections_mutex_);
    const auto it = connections_.find(connection_id);
    if (it == connections_.end()) {
        return nullptr;
    }
    return it->second;
}

void HttpServer::remove_connection(const std::uint64_t connection_id) {
    std::lock_guard lock(connections_mutex_);
    connections_.erase(connection_id);
}

void HttpServer::register_websocket_client(const std::uint64_t connection_id) {
    std::lock_guard lock(websocket_mutex_);
    websocket_clients_.insert(connection_id);
}

void HttpServer::unregister_websocket_client(const std::uint64_t connection_id) {
    std::lock_guard lock(websocket_mutex_);
    websocket_clients_.erase(connection_id);
}

SOCKET HttpServer::create_overlapped_socket() const {
    return ::WSASocketW(AF_INET,
                        SOCK_STREAM,
                        IPPROTO_TCP,
                        nullptr,
                        0,
                        WSA_FLAG_OVERLAPPED);
}

bool HttpServer::configure_listen_socket() {
    listen_socket_.reset(create_overlapped_socket());
    if (!listen_socket_.valid()) {
        utils::Logger::error("HTTP WSASocket() failed");
        return false;
    }

    int reuse = 1;
    if (::setsockopt(listen_socket_.get(),
                     SOL_SOCKET,
                     SO_REUSEADDR,
                     reinterpret_cast<const char*>(&reuse),
                     sizeof(reuse)) == SOCKET_ERROR) {
        utils::Logger::warn("HTTP setsockopt(SO_REUSEADDR) failed");
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(config_.http_port);

    if (InetPtonA(AF_INET, config_.bind_address.c_str(), &addr.sin_addr) != 1) {
        utils::Logger::error(
            std::format("HTTP invalid bind address: {}", config_.bind_address));
        return false;
    }

    if (::bind(listen_socket_.get(),
               reinterpret_cast<sockaddr*>(&addr),
               sizeof(addr)) == SOCKET_ERROR) {
        utils::Logger::error(std::format("HTTP bind() failed: {}", WSAGetLastError()));
        return false;
    }

    if (::listen(listen_socket_.get(), config_.listen_backlog) == SOCKET_ERROR) {
        utils::Logger::error(std::format("HTTP listen() failed: {}", WSAGetLastError()));
        return false;
    }

    return true;
}

bool HttpServer::set_tcp_nodelay(const SOCKET socket) const {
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

void HttpServer::accept_loop() {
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
                    std::format("HTTP accept() failed: {}", WSAGetLastError()));
            }
            continue;
        }

        if (!set_tcp_nodelay(client_socket)) {
            utils::Logger::warn("HTTP setsockopt(TCP_NODELAY) failed");
        }

        const std::uint64_t connection_id =
            next_connection_id_.fetch_add(1, std::memory_order_relaxed);

        char ip_buffer[INET_ADDRSTRLEN]{};
        InetNtopA(AF_INET, &client_addr.sin_addr, ip_buffer, sizeof(ip_buffer));

        auto connection = std::make_shared<HttpConnection>(connection_id,
                                                           network::Socket(client_socket),
                                                           config_.recv_buffer_size,
                                                           config_.http_max_header_bytes,
                                                           config_.http_max_body_bytes,
                                                           config_.http_max_ws_frame_bytes,
                                                           config_.max_payload_size);

        register_connection(connection, ip_buffer, ntohs(client_addr.sin_port));
    }
}

void HttpServer::register_connection(std::shared_ptr<HttpConnection> connection,
                                     const char* ip,
                                     const std::uint16_t port) {
    if (!connection) {
        return;
    }

    const std::uint64_t connection_id = connection->id();

    if (!iocp_port_.associate(connection->socket_handle(),
                              reinterpret_cast<ULONG_PTR>(connection.get()))) {
        utils::Logger::error(
            std::format("Failed to associate HTTP connection {} with IOCP", connection_id));
        connection->close();
        return;
    }

    {
        std::lock_guard lock(connections_mutex_);
        connections_[connection_id] = connection;
    }

    {
        std::lock_guard lock(strands_mutex_);
        strands_[connection_id] = std::make_unique<threading::Strand>(worker_pool_);
    }

    utils::Logger::info(std::format("HTTP client {} connected from {}:{}",
                                    connection_id,
                                    ip,
                                    port));

    connection->attach(
        [this](const std::uint64_t id, HttpRequest request) {
            on_http_request(id, std::move(request));
        },
        [this](const std::uint64_t id) {
            on_connection_close(id);
        },
        [this](const std::uint64_t id) {
            on_websocket_open(id);
        },
        [this](const std::uint64_t id,
               const websocket::Opcode opcode,
               std::vector<std::uint8_t> payload) {
            on_websocket_message(id, opcode, std::move(payload));
        },
        [this](const std::uint64_t id, protocol::Packet packet) {
            on_websocket_protocol_packet(id, std::move(packet));
        });

    connection->bind_iocp(&iocp_port_);
    connection->start_io();
}

bool HttpServer::try_websocket_upgrade(const std::uint64_t connection_id,
                                       const HttpRequest& request) {
    const auto handshake = websocket::parse_upgrade_request(request);
    if (!handshake.has_value()) {
        return false;
    }

    const auto connection = get_connection(connection_id);
    if (!connection || !connection->active()) {
        return false;
    }

    const auto response =
        websocket::make_upgrade_response(handshake->sec_key);

    if (!connection->queue_upgrade(response)) {
        utils::Logger::warn(
            std::format("Failed to queue WebSocket upgrade for client {}", connection_id));
        return true;
    }

    utils::Logger::info(std::format("WebSocket upgrade started for HTTP client {}", connection_id));
    return true;
}

void HttpServer::on_http_request(const std::uint64_t connection_id, HttpRequest request) {
    post_to_connection(connection_id, [this, connection_id, request = std::move(request)]() mutable {
        const auto connection = get_connection(connection_id);
        if (!connection || !connection->active()) {
            return;
        }

        const std::string_view target = request.target;
    const std::string_view ws_path = config_.websocket_path;

    if (target == ws_path || (target.size() > ws_path.size() &&
                              target.substr(0, ws_path.size()) == ws_path &&
                              (target[ws_path.size()] == '?' || target[ws_path.size()] == '/'))) {
        if (try_websocket_upgrade(connection_id, request)) {
            return;
        }
        connection->queue_response(
            HttpResponse::make_error(HttpStatus::BadRequest, "Invalid WebSocket handshake"),
            true);
        return;
    }

    HttpResponse response = route_request(request);
    const bool close_when_done = should_close_after_response(request, response);

        if (!connection->queue_response(std::move(response), close_when_done)) {
            utils::Logger::warn(
                std::format("Failed to queue HTTP response for client {}", connection_id));
        }
    });
}

void HttpServer::on_websocket_open(const std::uint64_t connection_id) {
    register_websocket_client(connection_id);

    post_to_connection(connection_id, [this, connection_id]() {
        const auto connection = get_connection(connection_id);
        if (connection && connection->is_websocket()) {
            const std::string welcome = std::format(
                R"({{"type":"system","event":"welcome","id":"ws:{}"}})",
                connection_id);
            (void)connection->send_ws_text(welcome);
        }
    });
}

void HttpServer::on_websocket_message(const std::uint64_t connection_id,
                                      const websocket::Opcode opcode,
                                      std::vector<std::uint8_t> payload) {
    post_to_connection(connection_id, [this, connection_id, opcode, payload = std::move(payload)]() {
        if (opcode == websocket::Opcode::Text) {
            const std::string_view text(reinterpret_cast<const char*>(payload.data()),
                                        payload.size());
            utils::Logger::info(
                std::format("WebSocket text from {}: {}", connection_id, text));

            const std::string formatted = std::format("[ws:{}] {}", connection_id, text);
            fanout_text_to_websocket_clients(connection_id, formatted);

            if (tcp_packet_bridge_) {
                const auto packet =
                    protocol::Packet::make_broadcast_text(connection_id, formatted);
                tcp_packet_bridge_(packet);
            }
            return;
        }
    });
}

void HttpServer::handle_file_packet(const std::uint64_t client_id, protocol::Packet packet) {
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
            std::format("WS file error from client {}: {}", client_id, outcome.error_message));
        send_ws_error(client_id, outcome.error_message);
        return;
    }

    if (outcome.control_packet.has_value()) {
        const auto connection = get_connection(client_id);
        if (connection && connection->is_websocket()) {
            (void)connection->send_ws_packet(*outcome.control_packet);

            if (outcome.control_packet->type() == protocol::PacketType::FileComplete) {
                if (const auto complete =
                        protocol::FilePayload::decode_complete(outcome.control_packet->payload())) {
                    notify_file_upload_complete(client_id, complete->transfer_id);
                }
            }
        }
    }

    if (outcome.result == media::FileTransferResult::Relay && outcome.relay_packet.has_value()) {
        relay_from_websocket(client_id, std::move(*outcome.relay_packet));
    }
}

void HttpServer::notify_file_upload_complete(const std::uint64_t connection_id,
                                             const std::uint64_t transfer_id) {
    post_to_connection(connection_id, [this, connection_id, transfer_id]() {
        const auto connection = get_connection(connection_id);
        if (connection && connection->is_websocket()) {
            const std::string ack = std::format(
                R"({{"type":"file","event":"upload-complete","transferId":{}}})",
                transfer_id);
            (void)connection->send_ws_text(ack);
        }
    });
}

void HttpServer::handle_stream_packet(const std::uint64_t client_id, protocol::Packet packet) {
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
            std::format("WS stream error from client {}: {}", client_id, outcome.error_message));
        send_ws_error(client_id, outcome.error_message);
        return;
    }

    if (outcome.result == media::StreamResult::Relay && outcome.relay_packet.has_value()) {
        relay_from_websocket(client_id, std::move(*outcome.relay_packet));
    }
}

void HttpServer::on_websocket_protocol_packet(const std::uint64_t connection_id,
                                              protocol::Packet packet) {
    post_to_connection(connection_id, [this, connection_id, packet = std::move(packet)]() mutable {
        using protocol::PacketType;

        switch (packet.type()) {
            case PacketType::Ping:
                post_to_connection(connection_id, [this, connection_id]() {
                    const auto connection = get_connection(connection_id);
                    if (connection) {
                        (void)connection->send_ws_packet(protocol::Packet::make_pong());
                    }
                });
                break;

            case PacketType::Text: {
                const std::string text = packet.payload_as_string();
                const std::string formatted = std::format("[ws:{}] {}", connection_id, text);
                fanout_text_to_websocket_clients(connection_id, formatted);
                if (tcp_packet_bridge_) {
                    tcp_packet_bridge_(
                        protocol::Packet::make_broadcast_text(connection_id, formatted));
                }
                break;
            }

            case PacketType::FileStart:
            case PacketType::FileChunk:
            case PacketType::FileEnd:
                handle_file_packet(connection_id, std::move(packet));
                break;

            case PacketType::StreamStart:
            case PacketType::StreamChunk:
            case PacketType::StreamEnd:
                handle_stream_packet(connection_id, std::move(packet));
                break;

            default:
                send_ws_error(connection_id, "Unsupported packet type");
                break;
        }
    });
}

HttpResponse HttpServer::route_request(const HttpRequest& request) const {
    if (request.target == "/health") {
        return HttpResponse::make_text(HttpStatus::Ok, "text/plain; charset=utf-8", "ok");
    }

    return static_files_.handle(request);
}

bool HttpServer::should_close_after_response(const HttpRequest& request,
                                             const HttpResponse& response) const {
    (void)response;
    const std::string_view connection = request.header("connection");
    if (connection == "close") {
        return true;
    }
    return !request.keep_alive();
}

void HttpServer::send_error(const std::uint64_t connection_id,
                            const HttpStatus status,
                            const std::string_view message) {
    const auto connection = get_connection(connection_id);
    if (!connection) {
        return;
    }
    connection->queue_response(HttpResponse::make_error(status, message), true);
}

void HttpServer::on_connection_close(const std::uint64_t connection_id) {
    file_transfers_.on_client_disconnect(connection_id);
    stream_relay_.on_client_disconnect(connection_id);
    unregister_websocket_client(connection_id);
    remove_connection_strand(connection_id);
    remove_connection(connection_id);
    utils::Logger::info(std::format("HTTP client {} removed", connection_id));
}

}  // namespace http
