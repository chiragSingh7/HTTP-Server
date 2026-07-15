#include "network/client_registry.hpp"

#include "protocol/serializer.hpp"
#include "utils/logger.hpp"

#include <format>

namespace network {

bool ClientRegistry::add(std::shared_ptr<ClientSession> session) {
    if (!session) {
        return false;
    }

    std::lock_guard lock(mutex_);
    const auto [it, inserted] = clients_.emplace(session->id(), std::move(session));
    return inserted;
}

void ClientRegistry::remove(const std::uint64_t client_id) {
    std::lock_guard lock(mutex_);
    clients_.erase(client_id);
}

std::shared_ptr<ClientSession> ClientRegistry::get(const std::uint64_t client_id) const {
    std::lock_guard lock(mutex_);
    const auto it = clients_.find(client_id);
    if (it == clients_.end()) {
        return nullptr;
    }
    return it->second;
}

void ClientRegistry::broadcast_packet(const protocol::Packet& packet,
                                      const std::uint64_t exclude_id) {
    const std::vector<std::uint8_t> frame = protocol::Serializer::serialize(packet);

    std::vector<std::shared_ptr<ClientSession>> snapshot;
    {
        std::lock_guard lock(mutex_);
        snapshot.reserve(clients_.size());
        for (const auto& [id, session] : clients_) {
            if (id != exclude_id && session && session->active()) {
                snapshot.push_back(session);
            }
        }
    }

    for (const auto& session : snapshot) {
        if (!session->send_frame(frame)) {
            utils::Logger::warn(
                std::format("Failed to send to client {}; scheduling removal", session->id()));
            remove(session->id());
        }
    }
}

std::size_t ClientRegistry::count() const {
    std::lock_guard lock(mutex_);
    return clients_.size();
}

std::vector<std::uint64_t> ClientRegistry::ids() const {
    std::lock_guard lock(mutex_);
    std::vector<std::uint64_t> result;
    result.reserve(clients_.size());
    for (const auto& [id, _] : clients_) {
        result.push_back(id);
    }
    return result;
}

std::vector<std::shared_ptr<ClientSession>> ClientRegistry::snapshot() const {
    std::lock_guard lock(mutex_);
    std::vector<std::shared_ptr<ClientSession>> result;
    result.reserve(clients_.size());
    for (const auto& [_, session] : clients_) {
        if (session) {
            result.push_back(session);
        }
    }
    return result;
}

}  // namespace network
