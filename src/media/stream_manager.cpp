#include "media/stream_manager.hpp"

#include <format>

namespace media {

StreamManager::StreamManager(const std::uint32_t max_chunk_size,
                             const std::size_t max_streams_per_client)
    : max_chunk_size_(max_chunk_size), max_streams_per_client_(max_streams_per_client) {}

StreamRelayOutcome StreamManager::on_start(const std::uint64_t client_id,
                                           protocol::Packet packet) {
    const auto info = protocol::MediaPayload::decode_start(packet.payload());
    if (!info.has_value()) {
        return {StreamResult::Error, std::nullopt, "Invalid StreamStart payload"};
    }

    if (info->stream_id == 0) {
        return {StreamResult::Error, std::nullopt, "Invalid stream id"};
    }

    const StreamKey key{client_id, info->stream_id};

    {
        std::lock_guard lock(mutex_);
        if (active_.contains(key)) {
            return {StreamResult::Error, std::nullopt, "Stream already active"};
        }

        std::size_t client_stream_count = 0;
        for (const auto& [active_key, _] : active_) {
            if (active_key.client_id == client_id) {
                ++client_stream_count;
            }
        }
        if (client_stream_count >= max_streams_per_client_) {
            return {StreamResult::Error, std::nullopt, "Too many active streams"};
        }

        StreamSession session{};
        session.stream_id = info->stream_id;
        session.client_id = client_id;
        session.media_type = info->media_type;
        session.timescale = info->timescale;
        session.meta = info->meta;
        active_.emplace(key, std::move(session));
    }

    return {StreamResult::Relay, to_broadcast_start(client_id, *info), ""};
}

StreamRelayOutcome StreamManager::on_chunk(const std::uint64_t client_id,
                                           protocol::Packet packet) {
    const auto info = protocol::MediaPayload::decode_chunk(packet.payload());
    if (!info.has_value()) {
        return {StreamResult::Error, std::nullopt, "Invalid StreamChunk payload"};
    }

    if (info->data.size() > max_chunk_size_) {
        return {StreamResult::Error, std::nullopt, "Stream chunk too large"};
    }

    const StreamKey key{client_id, info->stream_id};

    {
        std::lock_guard lock(mutex_);
        const auto it = active_.find(key);
        if (it == active_.end()) {
            return {StreamResult::Error, std::nullopt, "Unknown stream"};
        }

        StreamSession& session = it->second;
        if (info->sequence != session.next_sequence) {
            return {StreamResult::Error,
                    std::nullopt,
                    std::format("Unexpected sequence {} (expected {})",
                                info->sequence,
                                session.next_sequence)};
        }

        session.bytes_relayed += info->data.size();
        session.chunks_relayed += 1;
        session.next_sequence += 1;
    }

    return {StreamResult::Relay, to_broadcast_chunk(client_id, *info), ""};
}

StreamRelayOutcome StreamManager::on_end(const std::uint64_t client_id, protocol::Packet packet) {
    const auto info = protocol::MediaPayload::decode_end(packet.payload());
    if (!info.has_value()) {
        return {StreamResult::Error, std::nullopt, "Invalid StreamEnd payload"};
    }

    const StreamKey key{client_id, info->stream_id};
    protocol::StreamEndInfo relay_end = *info;

    {
        std::lock_guard lock(mutex_);
        const auto it = active_.find(key);
        if (it == active_.end()) {
            return {StreamResult::Error, std::nullopt, "Unknown stream"};
        }

        const StreamSession& session = it->second;

        if (session.chunks_relayed == 0 && relay_end.final_sequence != 0) {
            return {StreamResult::Error, std::nullopt, "Stream ended with no chunks"};
        }

        if (relay_end.final_sequence != session.chunks_relayed) {
            return {StreamResult::Error,
                    std::nullopt,
                    std::format("Final sequence mismatch (declared {}, relayed {})",
                                relay_end.final_sequence,
                                session.chunks_relayed)};
        }

        active_.erase(it);
    }

    return {StreamResult::Relay, to_broadcast_end(client_id, relay_end), ""};
}

void StreamManager::on_client_disconnect(const std::uint64_t client_id) {
    std::lock_guard lock(mutex_);
    for (auto it = active_.begin(); it != active_.end();) {
        if (it->first.client_id == client_id) {
            it = active_.erase(it);
        } else {
            ++it;
        }
    }
}

protocol::Packet StreamManager::to_broadcast_start(const std::uint64_t source_id,
                                                   const protocol::StreamStartInfo& info) {
    protocol::Packet packet(protocol::PacketType::StreamBroadcastStart, source_id, {});
    packet.set_payload(protocol::MediaPayload::encode_start(info));
    return packet;
}

protocol::Packet StreamManager::to_broadcast_chunk(const std::uint64_t source_id,
                                                   const protocol::StreamChunkInfo& info) {
    protocol::Packet packet(protocol::PacketType::StreamBroadcastChunk, source_id, {});
    packet.set_payload(protocol::MediaPayload::encode_chunk(info));
    return packet;
}

protocol::Packet StreamManager::to_broadcast_end(const std::uint64_t source_id,
                                                 const protocol::StreamEndInfo& info) {
    protocol::Packet packet(protocol::PacketType::StreamBroadcastEnd, source_id, {});
    packet.set_payload(protocol::MediaPayload::encode_end(info));
    return packet;
}

}  // namespace media
