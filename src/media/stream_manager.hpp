#pragma once

#include "media/stream_session.hpp"
#include "protocol/media_payload.hpp"
#include "protocol/packet.hpp"

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace media {

enum class StreamResult {
    Relay,
    Error,
    Ignored,
};

struct StreamRelayOutcome {
    StreamResult result{StreamResult::Ignored};
    std::optional<protocol::Packet> relay_packet;
    std::string error_message;
};

class StreamManager {
public:
    explicit StreamManager(std::uint32_t max_chunk_size, std::size_t max_streams_per_client = 4);

    StreamRelayOutcome on_start(std::uint64_t client_id, protocol::Packet packet);
    StreamRelayOutcome on_chunk(std::uint64_t client_id, protocol::Packet packet);
    StreamRelayOutcome on_end(std::uint64_t client_id, protocol::Packet packet);
    void on_client_disconnect(std::uint64_t client_id);

private:
    struct StreamKey {
        std::uint64_t client_id{0};
        std::uint64_t stream_id{0};

        bool operator==(const StreamKey& other) const noexcept {
            return client_id == other.client_id && stream_id == other.stream_id;
        }
    };

    struct StreamKeyHash {
        std::size_t operator()(const StreamKey& key) const noexcept {
            return std::hash<std::uint64_t>{}(key.client_id ^ (key.stream_id << 1));
        }
    };

    [[nodiscard]] static protocol::Packet to_broadcast_start(std::uint64_t source_id,
                                                             const protocol::StreamStartInfo& info);
    [[nodiscard]] static protocol::Packet to_broadcast_chunk(std::uint64_t source_id,
                                                             const protocol::StreamChunkInfo& info);
    [[nodiscard]] static protocol::Packet to_broadcast_end(std::uint64_t source_id,
                                                           const protocol::StreamEndInfo& info);

    std::uint32_t max_chunk_size_;
    std::size_t max_streams_per_client_;

    mutable std::mutex mutex_;
    std::unordered_map<StreamKey, StreamSession, StreamKeyHash> active_;
};

}  // namespace media
