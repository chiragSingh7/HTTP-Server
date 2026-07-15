#pragma once

#include "media/file_transfer_session.hpp"
#include "protocol/file_payload.hpp"
#include "protocol/packet.hpp"

#include <cstdint>
#include <mutex>
#include <optional>
#include <unordered_map>

namespace media {

enum class FileTransferResult {
    Relay,
    Error,
    Ignored,
};

struct FileRelayOutcome {
    FileTransferResult result{FileTransferResult::Ignored};
    std::optional<protocol::Packet> relay_packet;
    std::optional<protocol::Packet> control_packet;
    std::string error_message;
};

class FileTransferManager {
public:
    explicit FileTransferManager(std::uint64_t max_file_size, std::uint32_t max_chunk_size);

    FileRelayOutcome on_start(std::uint64_t client_id, protocol::Packet packet);
    FileRelayOutcome on_chunk(std::uint64_t client_id, protocol::Packet packet);
    FileRelayOutcome on_end(std::uint64_t client_id, protocol::Packet packet);
    void on_client_disconnect(std::uint64_t client_id);

private:
    struct TransferKey {
        std::uint64_t client_id{0};
        std::uint64_t transfer_id{0};

        bool operator==(const TransferKey& other) const noexcept {
            return client_id == other.client_id && transfer_id == other.transfer_id;
        }
    };

    struct TransferKeyHash {
        std::size_t operator()(const TransferKey& key) const noexcept {
            return std::hash<std::uint64_t>{}(key.client_id ^ (key.transfer_id << 1));
        }
    };

    [[nodiscard]] static protocol::Packet to_broadcast_start(std::uint64_t source_id,
                                                             const protocol::FileStartInfo& info);
    [[nodiscard]] static protocol::Packet to_broadcast_chunk(std::uint64_t source_id,
                                                             const protocol::FileChunkInfo& info);
    [[nodiscard]] static protocol::Packet to_broadcast_end(std::uint64_t source_id,
                                                             const protocol::FileEndInfo& info);
    [[nodiscard]] static protocol::Packet make_chunk_ack(const FileTransferSession& session,
                                                         std::uint32_t chunk_index);
    [[nodiscard]] static protocol::Packet make_missing(const FileTransferSession& session,
                                                       const std::vector<std::uint32_t>& indices);
    [[nodiscard]] static protocol::Packet make_complete(const FileTransferSession& session,
                                                        std::uint32_t crc32);
    [[nodiscard]] static protocol::Packet make_start_ack(const FileTransferSession& session);

    [[nodiscard]] static std::uint32_t expected_chunk_count(std::uint64_t file_size,
                                                            std::uint32_t chunk_size);
    [[nodiscard]] static std::uint32_t expected_chunk_bytes(const FileTransferSession& session,
                                                            std::uint32_t chunk_index);
    [[nodiscard]] std::vector<std::uint32_t> collect_missing_indices(
        const FileTransferSession& session) const;
    [[nodiscard]] bool is_transfer_complete(const FileTransferSession& session) const;

    std::uint64_t max_file_size_;
    std::uint32_t max_chunk_size_;
    static constexpr std::uint32_t kMaxEndRequests = 64;

    mutable std::mutex mutex_;
    std::unordered_map<TransferKey, FileTransferSession, TransferKeyHash> active_;
};

}  // namespace media
