#include "core/server_config.hpp"
#include "http/http_server.hpp"
#include "network/tcp_server.hpp"
#include "protocol/packet.hpp"
#include "network/winsock_init.hpp"
#include "utils/logger.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <format>
#include <thread>

namespace {

std::atomic<bool> g_shutdown_requested{false};

void signal_handler(int) {
    g_shutdown_requested.store(true, std::memory_order_release);
}

}  // namespace

int main() {
    try {
        network::WinsockInit winsock;

        std::signal(SIGINT, signal_handler);
        std::signal(SIGTERM, signal_handler);

        core::ServerConfig config;
        config.port = 9000;

        network::TcpServer server(config);
        http::HttpServer http_server(config);

        http_server.set_tcp_packet_bridge([&server](const protocol::Packet& packet) {
            server.fanout_packet_to_tcp_clients(packet);
        });
        server.set_websocket_text_bridge([&http_server](const std::string_view message) {
            http_server.fanout_text_to_websocket_clients(0, message);
        });
        server.set_websocket_packet_bridge([&http_server](const protocol::Packet& packet) {
            http_server.fanout_packet_to_websocket_clients(0, packet);
        });

        server.start();
        http_server.start();

        utils::Logger::info("Server running. Press Ctrl+C to stop.");
        utils::Logger::info(std::format(
            "Binary TCP :{} | Browser http://127.0.0.1:{} | WS ws://127.0.0.1:{}{}",
            config.port,
            config.http_port,
            config.http_port,
            config.websocket_path));

        while (!g_shutdown_requested.load(std::memory_order_acquire)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }

        utils::Logger::info("Shutdown requested...");
        http_server.stop();
        server.stop();
    } catch (const std::exception& ex) {
        utils::Logger::error(std::format("Fatal error: {}", ex.what()));
        return 1;
    }

    return 0;
}
