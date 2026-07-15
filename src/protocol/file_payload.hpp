#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace protocol {

inline constexpr std::uint16_t kMaxFilenameLength = 255;

#pragma pack(push, 1)
struct FileStartFields {
    std::uint64_t transfer_id{0};
    std::uint64_t file_size{0};
    std::uint32_t chunk_size{0};
    std::uint16_t filename_length{0};
};
#pragma pack(pop)

#pragma pack(push, 1)
struct FileChunkFields {
    std::uint64_t transfer_id{0};
    std::uint32_t chunk_index{0};
    std::uint32_t data_length{0};
};
#pragma pack(pop)

inline constexpr std::size_t kFileChunkFieldsSize = sizeof(FileChunkFields);

#pragma pack(push, 1)
struct FileEndFields {
    std::uint64_t transfer_id{0};
    std::uint32_t chunk_count{0};
    std::uint32_t crc32{0};
};
#pragma pack(pop)

struct FileStartInfo {
    std::uint64_t transfer_id{0};
    std::uint64_t file_size{0};
    std::uint32_t chunk_size{0};
    std::string filename;
};

struct FileChunkInfo {
    std::uint64_t transfer_id{0};
    std::uint32_t chunk_index{0};
    std::span<const std::uint8_t> data;
};

struct FileEndInfo {
    std::uint64_t transfer_id{0};
    std::uint32_t chunk_count{0};
    std::uint32_t crc32{0};
};

struct FileChunkAckInfo {
    std::uint64_t transfer_id{0};
    std::uint32_t chunk_index{0};
    std::uint64_t bytes_received{0};
};

struct FileMissingInfo {
    std::uint64_t transfer_id{0};
    std::vector<std::uint32_t> missing_indices;
};

struct FileCompleteInfo {
    std::uint64_t transfer_id{0};
    std::uint32_t crc32{0};
};

struct FileStartAckInfo {
    std::uint64_t transfer_id{0};
};

inline constexpr std::size_t kMaxFileMissingIndices = 4096;

class FilePayload {
public:
    [[nodiscard]] static std::vector<std::uint8_t> encode_start(const FileStartInfo& info);
    [[nodiscard]] static std::optional<FileStartInfo> decode_start(std::span<const std::uint8_t> payload);

    [[nodiscard]] static std::vector<std::uint8_t> encode_chunk(const FileChunkInfo& info);
    [[nodiscard]] static std::optional<FileChunkInfo> decode_chunk(std::span<const std::uint8_t> payload);

    [[nodiscard]] static std::vector<std::uint8_t> encode_end(const FileEndInfo& info);
    [[nodiscard]] static std::optional<FileEndInfo> decode_end(std::span<const std::uint8_t> payload);

    [[nodiscard]] static std::vector<std::uint8_t> encode_chunk_ack(const FileChunkAckInfo& info);
    [[nodiscard]] static std::optional<FileChunkAckInfo> decode_chunk_ack(std::span<const std::uint8_t> payload);

    [[nodiscard]] static std::vector<std::uint8_t> encode_missing(const FileMissingInfo& info);
    [[nodiscard]] static std::optional<FileMissingInfo> decode_missing(std::span<const std::uint8_t> payload);

    [[nodiscard]] static std::vector<std::uint8_t> encode_complete(const FileCompleteInfo& info);
    [[nodiscard]] static std::optional<FileCompleteInfo> decode_complete(std::span<const std::uint8_t> payload);

    [[nodiscard]] static std::vector<std::uint8_t> encode_start_ack(const FileStartAckInfo& info);
    [[nodiscard]] static std::optional<FileStartAckInfo> decode_start_ack(std::span<const std::uint8_t> payload);
};

}  // namespace protocol
