#include "media/file_transfer_manager.hpp"

#include <format>

namespace media {

FileTransferManager::FileTransferManager(const std::uint64_t max_file_size,
                                         const std::uint32_t max_chunk_size)
    : max_file_size_(max_file_size), max_chunk_size_(max_chunk_size) {}

std::uint32_t FileTransferManager::expected_chunk_count(const std::uint64_t file_size,
                                                        const std::uint32_t chunk_size) {
    if (file_size == 0) {
        return 0;
    }
    return static_cast<std::uint32_t>((file_size + chunk_size - 1) / chunk_size);
}

std::uint32_t FileTransferManager::expected_chunk_bytes(const FileTransferSession& session,
                                                          const std::uint32_t chunk_index) {
    if (session.expected_chunk_count == 0) {
        return 0;
    }

    if (chunk_index + 1 < session.expected_chunk_count) {
        return session.chunk_size;
    }

    const std::uint64_t remainder =
        session.file_size - static_cast<std::uint64_t>(session.expected_chunk_count - 1) *
                                session.chunk_size;
    return static_cast<std::uint32_t>(remainder);
}

std::vector<std::uint32_t> FileTransferManager::collect_missing_indices(
    const FileTransferSession& session) const {
    std::vector<std::uint32_t> missing;
    missing.reserve(session.expected_chunk_count);

    for (std::uint32_t index = 0; index < session.expected_chunk_count; ++index) {
        if (index >= session.chunk_received.size() || !session.chunk_received[index]) {
            missing.push_back(index);
            if (missing.size() >= protocol::kMaxFileMissingIndices) {
                break;
            }
        }
    }

    return missing;
}

bool FileTransferManager::is_transfer_complete(const FileTransferSession& session) const {
    if (session.bytes_received != session.file_size) {
        return false;
    }

    if (session.expected_chunk_count == 0) {
        return session.file_size == 0;
    }

    if (session.chunk_received.size() != session.expected_chunk_count) {
        return false;
    }

    for (const bool received : session.chunk_received) {
        if (!received) {
            return false;
        }
    }

    return true;
}

protocol::Packet FileTransferManager::make_chunk_ack(const FileTransferSession& session,
                                                     const std::uint32_t chunk_index) {
    protocol::FileChunkAckInfo ack{};
    ack.transfer_id = session.transfer_id;
    ack.chunk_index = chunk_index;
    ack.bytes_received = session.bytes_received;

    protocol::Packet packet(protocol::PacketType::FileChunkAck, session.client_id, {});
    packet.set_payload(protocol::FilePayload::encode_chunk_ack(ack));
    return packet;
}

protocol::Packet FileTransferManager::make_missing(const FileTransferSession& session,
                                                 const std::vector<std::uint32_t>& indices) {
    protocol::FileMissingInfo missing{};
    missing.transfer_id = session.transfer_id;
    missing.missing_indices = indices;

    protocol::Packet packet(protocol::PacketType::FileMissing, session.client_id, {});
    packet.set_payload(protocol::FilePayload::encode_missing(missing));
    return packet;
}

protocol::Packet FileTransferManager::make_complete(const FileTransferSession& session,
                                                  const std::uint32_t crc32) {
    protocol::FileCompleteInfo complete{};
    complete.transfer_id = session.transfer_id;
    complete.crc32 = crc32;

    protocol::Packet packet(protocol::PacketType::FileComplete, session.client_id, {});
    packet.set_payload(protocol::FilePayload::encode_complete(complete));
    return packet;
}

protocol::Packet FileTransferManager::make_start_ack(const FileTransferSession& session) {
    protocol::FileStartAckInfo ack{};
    ack.transfer_id = session.transfer_id;

    protocol::Packet packet(protocol::PacketType::FileStartAck, session.client_id, {});
    packet.set_payload(protocol::FilePayload::encode_start_ack(ack));
    return packet;
}

FileRelayOutcome FileTransferManager::on_start(const std::uint64_t client_id,
                                               protocol::Packet packet) {
    const auto info = protocol::FilePayload::decode_start(packet.payload());
    if (!info.has_value()) {
        return {FileTransferResult::Error, std::nullopt, std::nullopt, "Invalid FileStart payload"};
    }

    if (info->file_size > max_file_size_) {
        return {FileTransferResult::Error, std::nullopt, std::nullopt, "File size not allowed"};
    }

    if (info->chunk_size == 0 || info->chunk_size > max_chunk_size_) {
        return {FileTransferResult::Error, std::nullopt, std::nullopt, "Chunk size not allowed"};
    }

    const TransferKey key{client_id, info->transfer_id};

    FileTransferSession session{};
    session.transfer_id = info->transfer_id;
    session.client_id = client_id;
    session.file_size = info->file_size;
    session.chunk_size = info->chunk_size;
    session.filename = info->filename;
    session.expected_chunk_count = expected_chunk_count(info->file_size, info->chunk_size);
    session.chunk_received.assign(session.expected_chunk_count, false);

    {
        std::lock_guard lock(mutex_);
        auto existing = active_.find(key);
        if (existing != active_.end()) {
            active_.erase(existing);
        }
        active_.emplace(key, session);
    }

    const protocol::Packet start_ack = make_start_ack(session);
    return {FileTransferResult::Relay, to_broadcast_start(client_id, *info), start_ack, ""};
}

FileRelayOutcome FileTransferManager::on_chunk(const std::uint64_t client_id,
                                               protocol::Packet packet) {
    const auto info = protocol::FilePayload::decode_chunk(packet.payload());
    if (!info.has_value()) {
        return {FileTransferResult::Error, std::nullopt, std::nullopt, "Invalid FileChunk payload"};
    }

    if (info->data.size() > max_chunk_size_) {
        return {FileTransferResult::Error, std::nullopt, std::nullopt, "Chunk data too large"};
    }

    const TransferKey key{client_id, info->transfer_id};

    std::lock_guard lock(mutex_);
    const auto it = active_.find(key);
    if (it == active_.end()) {
        return {FileTransferResult::Error, std::nullopt, std::nullopt, "Unknown transfer"};
    }

    FileTransferSession& session = it->second;

    if (info->chunk_index >= session.expected_chunk_count) {
        return {FileTransferResult::Error,
                std::nullopt,
                std::nullopt,
                std::format("Chunk index {} out of range (max {})",
                            info->chunk_index,
                            session.expected_chunk_count)};
    }

    const std::uint32_t expected_bytes = expected_chunk_bytes(session, info->chunk_index);
    if (info->data.size() != expected_bytes) {
        return {FileTransferResult::Error,
                std::nullopt,
                std::nullopt,
                std::format("Chunk {} size mismatch (got {}, expected {})",
                            info->chunk_index,
                            info->data.size(),
                            expected_bytes)};
    }

    const protocol::Packet ack = make_chunk_ack(session, info->chunk_index);

    if (session.chunk_received[info->chunk_index]) {
        return {FileTransferResult::Ignored, std::nullopt, ack, ""};
    }

    session.chunk_received[info->chunk_index] = true;
    session.bytes_received += info->data.size();

    return {FileTransferResult::Relay, to_broadcast_chunk(client_id, *info), ack, ""};
}

FileRelayOutcome FileTransferManager::on_end(const std::uint64_t client_id,
                                             protocol::Packet packet) {
    const auto info = protocol::FilePayload::decode_end(packet.payload());
    if (!info.has_value()) {
        return {FileTransferResult::Error, std::nullopt, std::nullopt, "Invalid FileEnd payload"};
    }

    const TransferKey key{client_id, info->transfer_id};

    std::lock_guard lock(mutex_);
    const auto it = active_.find(key);
    if (it == active_.end()) {
        return {FileTransferResult::Error, std::nullopt, std::nullopt, "Unknown transfer"};
    }

    FileTransferSession& session = it->second;
    session.end_request_count += 1;
    session.expected_crc32 = info->crc32;

    if (session.end_request_count > kMaxEndRequests) {
        active_.erase(it);
        return {FileTransferResult::Error,
                std::nullopt,
                std::nullopt,
                "File transfer abandoned after too many incomplete end requests"};
    }

    if (!is_transfer_complete(session)) {
        const auto missing = collect_missing_indices(session);
        return {FileTransferResult::Ignored,
                std::nullopt,
                make_missing(session, missing),
                std::format("Missing {} chunk(s)", missing.size())};
    }

    if (info->chunk_count != session.expected_chunk_count) {
        return {FileTransferResult::Error,
                std::nullopt,
                std::nullopt,
                std::format("Chunk count mismatch (declared {}, expected {})",
                            info->chunk_count,
                            session.expected_chunk_count)};
    }

    protocol::FileEndInfo relay_end{};
    relay_end.transfer_id = session.transfer_id;
    relay_end.chunk_count = session.expected_chunk_count;
    relay_end.crc32 = info->crc32;

    const protocol::Packet complete = make_complete(session, info->crc32);
    const protocol::Packet broadcast = to_broadcast_end(client_id, relay_end);
    active_.erase(it);

    return {FileTransferResult::Relay, broadcast, complete, ""};
}

void FileTransferManager::on_client_disconnect(const std::uint64_t client_id) {
    std::lock_guard lock(mutex_);
    for (auto it = active_.begin(); it != active_.end();) {
        if (it->first.client_id == client_id) {
            it = active_.erase(it);
        } else {
            ++it;
        }
    }
}

protocol::Packet FileTransferManager::to_broadcast_start(const std::uint64_t source_id,
                                                           const protocol::FileStartInfo& info) {
    protocol::Packet packet(protocol::PacketType::FileBroadcastStart, source_id, {});
    packet.set_payload(protocol::FilePayload::encode_start(info));
    return packet;
}

protocol::Packet FileTransferManager::to_broadcast_chunk(const std::uint64_t source_id,
                                                         const protocol::FileChunkInfo& info) {
    protocol::Packet packet(protocol::PacketType::FileBroadcastChunk, source_id, {});
    packet.set_payload(protocol::FilePayload::encode_chunk(info));
    return packet;
}

protocol::Packet FileTransferManager::to_broadcast_end(const std::uint64_t source_id,
                                                       const protocol::FileEndInfo& info) {
    protocol::Packet packet(protocol::PacketType::FileBroadcastEnd, source_id, {});
    packet.set_payload(protocol::FilePayload::encode_end(info));
    return packet;
}

}  // namespace media
