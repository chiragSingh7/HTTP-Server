#pragma once

#include "network/iocp/io_operation.hpp"
#include "network/socket.hpp"
#include "protocol/frame_reader.hpp"
#include "protocol/packet.hpp"

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace network {

class IocpPort;

using TaskPoster = std::function<void(std::function<void()>)>;
using DisconnectCallback = std::function<void(std::uint64_t client_id)>;

class ClientSession : public std::enable_shared_from_this<ClientSession> {
public:
    ClientSession(std::uint64_t id,
                  Socket socket,
                  std::size_t recv_buffer_size,
                  std::size_t max_payload_size);

    ~ClientSession();

    ClientSession(const ClientSession&) = delete;
    ClientSession& operator=(const ClientSession&) = delete;

    void attach(TaskPoster poster,
                std::function<void(std::uint64_t, protocol::Packet)> on_packet,
                DisconnectCallback on_disconnect);

    void bind_iocp(IocpPort* port);
    void start_io();
    void close();

    void on_io_complete(IoOperation* operation, DWORD bytes_transferred, bool success);

    [[nodiscard]] std::uint64_t id() const { return id_; }
    [[nodiscard]] SOCKET socket_handle() const { return socket_.get(); }
    [[nodiscard]] bool send_frame(std::vector<std::uint8_t> frame);
    [[nodiscard]] bool send_packet(const protocol::Packet& packet);
    [[nodiscard]] bool active() const { return active_.load(std::memory_order_acquire); }

private:
    void dispatch_packets();
    void post_receive();
    void handle_receive(DWORD bytes_transferred, bool success);
    void handle_send(DWORD bytes_transferred, bool success);
    void try_start_send();
    bool continue_send_locked();
    void handle_disconnect(const char* reason);

    std::uint64_t id_;
    Socket socket_;
    std::size_t recv_buffer_size_;
    std::size_t max_payload_size_;

    IocpPort* iocp_{nullptr};
    IoOperation recv_operation_{};
    std::unique_ptr<IoOperation> send_operation_;

    protocol::FrameReader frame_reader_;
    std::vector<char> recv_buffer_;

    mutable std::mutex send_mutex_;
    std::deque<std::vector<std::uint8_t>> outbound_queue_;

    TaskPoster poster_;
    std::function<void(std::uint64_t, protocol::Packet)> on_packet_;
    DisconnectCallback on_disconnect_;

    std::atomic<bool> active_{false};
    std::atomic<bool> disconnecting_{false};
    std::atomic<bool> recv_posted_{false};
    std::atomic<bool> send_in_progress_{false};
};

}  // namespace network
