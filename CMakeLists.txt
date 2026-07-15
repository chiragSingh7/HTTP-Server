cmake_minimum_required(VERSION 3.20)
project(RealtimeServer VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /permissive- /Zc:__cplusplus)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

set(SERVER_SOURCES
    src/main.cpp
    src/core/relay_bridge.cpp
    src/protocol/packet.cpp
    src/protocol/serializer.cpp
    src/protocol/frame_reader.cpp
    src/protocol/file_payload.cpp
    src/protocol/media_payload.cpp
    src/media/file_transfer_manager.cpp
    src/media/stream_manager.cpp
    src/threading/task_queue.cpp
    src/threading/thread_pool.cpp
    src/threading/strand.cpp
    src/network/socket_utils.cpp
    src/network/iocp/iocp_port.cpp
    src/network/client_session.cpp
    src/network/client_registry.cpp
    src/network/tcp_server.cpp
    src/http/http_types.cpp
    src/http/http_request.cpp
    src/http/http_response.cpp
    src/http/http_parser.cpp
    src/http/mime_types.cpp
    src/http/static_file_handler.cpp
    src/http/http_connection.cpp
    src/http/http_server.cpp
    src/websocket/base64.cpp
    src/websocket/websocket_handshake.cpp
    src/websocket/websocket_frame.cpp
    src/websocket/websocket_parser.cpp
)

add_executable(realtime_server ${SERVER_SOURCES})

target_include_directories(realtime_server PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(WIN32)
    target_link_libraries(realtime_server PRIVATE ws2_32 advapi32)
endif()
