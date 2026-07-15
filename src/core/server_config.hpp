#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace core {

struct ServerConfig {
    std::string bind_address{"0.0.0.0"};
    std::uint16_t port{9000};
    std::uint16_t http_port{8080};
    std::filesystem::path http_document_root{"www"};
    std::size_t recv_buffer_size{65536};
    std::size_t max_payload_size{262144};
    std::uint64_t max_file_size{100ULL * 1024ULL * 1024ULL};
    std::uint32_t max_chunk_size{256 * 1024};
    std::size_t max_streams_per_client{4};
    std::size_t worker_thread_count{4};
    std::size_t iocp_worker_count{4};
    std::size_t http_worker_thread_count{2};
    std::size_t http_iocp_worker_count{2};
    std::size_t http_max_header_bytes{16384};
    std::size_t http_max_body_bytes{1048576};
    std::size_t http_max_ws_frame_bytes{1048576};
    std::string websocket_path{"/ws"};
    int listen_backlog{128};
    bool tcp_nodelay{true};
};

}  // namespace core
