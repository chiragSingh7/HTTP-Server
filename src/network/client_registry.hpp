#pragma once

#include "network/client_session.hpp"
#include "protocol/packet.hpp"

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

namespace network {

class ClientRegistry {
public:
    bool add(std::shared_ptr<ClientSession> session);
    void remove(std::uint64_t client_id);
    [[nodiscard]] std::shared_ptr<ClientSession> get(std::uint64_t client_id) const;
    void broadcast_packet(const protocol::Packet& packet, std::uint64_t exclude_id = 0);
    [[nodiscard]] std::size_t count() const;
    [[nodiscard]] std::vector<std::uint64_t> ids() const;
    [[nodiscard]] std::vector<std::shared_ptr<ClientSession>> snapshot() const;

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::uint64_t, std::shared_ptr<ClientSession>> clients_;
};

}  // namespace network
