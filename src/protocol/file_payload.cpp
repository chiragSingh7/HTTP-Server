#include "protocol/file_payload.hpp"

#include <cstring>

namespace protocol {

namespace {

bool valid_filename_length(const std::uint16_t len) noexcept {
    return len <= kMaxFilenameLength;
}

}  // namespace

std::vector<std::uint8_t> FilePayload::encode_start(const FileStartInfo& info) {
    FileStartFields fields{};
    fields.transfer_id = info.transfer_id;
    fields.file_size = info.file_size;
    fields.chunk_size = info.chunk_size;
    fields.filename_length = static_cast<std::uint16_t>(info.filename.size());

    std::vector<std::uint8_t> payload(sizeof(FileStartFields) + info.filename.size());
    std::memcpy(payload.data(), &fields, sizeof(FileStartFields));
    if (!info.filename.empty()) {
        std::memcpy(payload.data() + sizeof(FileStartFields),
                    info.filename.data(),
                    info.filename.size());
    }
    return payload;
}

std::optional<FileStartInfo> FilePayload::decode_start(const std::span<const std::uint8_t> payload) {
    if (payload.size() < sizeof(FileStartFields)) {
        return std::nullopt;
    }

    FileStartFields fields{};
    std::memcpy(&fields, payload.data(), sizeof(FileStartFields));

    if (!valid_filename_length(fields.filename_length)) {
        return std::nullopt;
    }

    const std::size_t expected = sizeof(FileStartFields) + fields.filename_length;
    if (payload.size() != expected) {
        return std::nullopt;
    }

    FileStartInfo info{};
    info.transfer_id = fields.transfer_id;
    info.file_size = fields.file_size;
    info.chunk_size = fields.chunk_size;
    info.filename.assign(reinterpret_cast<const char*>(payload.data() + sizeof(FileStartFields)),
                         fields.filename_length);
    if (info.filename.empty()) {
        info.filename = "upload.bin";
    }
    return info;
}

std::vector<std::uint8_t> FilePayload::encode_chunk(const FileChunkInfo& info) {
    FileChunkFields fields{};
    fields.transfer_id = info.transfer_id;
    fields.chunk_index = info.chunk_index;
    fields.data_length = static_cast<std::uint32_t>(info.data.size());

    std::vector<std::uint8_t> payload(kFileChunkFieldsSize + info.data.size());
    std::memcpy(payload.data(), &fields, kFileChunkFieldsSize);
    if (!info.data.empty()) {
        std::memcpy(payload.data() + kFileChunkFieldsSize, info.data.data(), info.data.size());
    }
    return payload;
}

std::optional<FileChunkInfo> FilePayload::decode_chunk(const std::span<const std::uint8_t> payload) {
    if (payload.size() < kFileChunkFieldsSize) {
        return std::nullopt;
    }

    FileChunkFields fields{};
    std::memcpy(&fields, payload.data(), kFileChunkFieldsSize);

    const std::size_t expected = kFileChunkFieldsSize + fields.data_length;
    if (payload.size() != expected) {
        return std::nullopt;
    }

    FileChunkInfo info{};
    info.transfer_id = fields.transfer_id;
    info.chunk_index = fields.chunk_index;
    info.data = std::span<const std::uint8_t>(payload.data() + kFileChunkFieldsSize,
                                                fields.data_length);
    return info;
}

std::vector<std::uint8_t> FilePayload::encode_end(const FileEndInfo& info) {
    FileEndFields fields{};
    fields.transfer_id = info.transfer_id;
    fields.chunk_count = info.chunk_count;
    fields.crc32 = info.crc32;

    std::vector<std::uint8_t> payload(sizeof(FileEndFields));
    std::memcpy(payload.data(), &fields, sizeof(FileEndFields));
    return payload;
}

std::optional<FileEndInfo> FilePayload::decode_end(const std::span<const std::uint8_t> payload) {
    if (payload.size() != sizeof(FileEndFields)) {
        return std::nullopt;
    }

    FileEndFields fields{};
    std::memcpy(&fields, payload.data(), sizeof(FileEndFields));

    FileEndInfo info{};
    info.transfer_id = fields.transfer_id;
    info.chunk_count = fields.chunk_count;
    info.crc32 = fields.crc32;
    return info;
}

#pragma pack(push, 1)
struct FileChunkAckFields {
    std::uint64_t transfer_id{0};
    std::uint32_t chunk_index{0};
    std::uint64_t bytes_received{0};
};
#pragma pack(pop)

#pragma pack(push, 1)
struct FileMissingHeader {
    std::uint64_t transfer_id{0};
    std::uint32_t missing_count{0};
};
#pragma pack(pop)

#pragma pack(push, 1)
struct FileCompleteFields {
    std::uint64_t transfer_id{0};
    std::uint32_t crc32{0};
};
#pragma pack(pop)

std::vector<std::uint8_t> FilePayload::encode_chunk_ack(const FileChunkAckInfo& info) {
    FileChunkAckFields fields{};
    fields.transfer_id = info.transfer_id;
    fields.chunk_index = info.chunk_index;
    fields.bytes_received = info.bytes_received;

    std::vector<std::uint8_t> payload(sizeof(FileChunkAckFields));
    std::memcpy(payload.data(), &fields, sizeof(FileChunkAckFields));
    return payload;
}

std::optional<FileChunkAckInfo> FilePayload::decode_chunk_ack(const std::span<const std::uint8_t> payload) {
    if (payload.size() != sizeof(FileChunkAckFields)) {
        return std::nullopt;
    }

    FileChunkAckFields fields{};
    std::memcpy(&fields, payload.data(), sizeof(FileChunkAckFields));

    FileChunkAckInfo info{};
    info.transfer_id = fields.transfer_id;
    info.chunk_index = fields.chunk_index;
    info.bytes_received = fields.bytes_received;
    return info;
}

std::vector<std::uint8_t> FilePayload::encode_missing(const FileMissingInfo& info) {
    FileMissingHeader header{};
    header.transfer_id = info.transfer_id;
    header.missing_count = static_cast<std::uint32_t>(info.missing_indices.size());

    std::vector<std::uint8_t> payload(sizeof(FileMissingHeader) +
                                      info.missing_indices.size() * sizeof(std::uint32_t));
    std::memcpy(payload.data(), &header, sizeof(FileMissingHeader));
    if (!info.missing_indices.empty()) {
        std::memcpy(payload.data() + sizeof(FileMissingHeader),
                    info.missing_indices.data(),
                    info.missing_indices.size() * sizeof(std::uint32_t));
    }
    return payload;
}

std::optional<FileMissingInfo> FilePayload::decode_missing(const std::span<const std::uint8_t> payload) {
    if (payload.size() < sizeof(FileMissingHeader)) {
        return std::nullopt;
    }

    FileMissingHeader header{};
    std::memcpy(&header, payload.data(), sizeof(FileMissingHeader));

    const std::size_t expected =
        sizeof(FileMissingHeader) + static_cast<std::size_t>(header.missing_count) * sizeof(std::uint32_t);
    if (payload.size() != expected) {
        return std::nullopt;
    }

    FileMissingInfo info{};
    info.transfer_id = header.transfer_id;
    info.missing_indices.resize(header.missing_count);
    if (header.missing_count > 0) {
        std::memcpy(info.missing_indices.data(),
                    payload.data() + sizeof(FileMissingHeader),
                    static_cast<std::size_t>(header.missing_count) * sizeof(std::uint32_t));
    }
    return info;
}

std::vector<std::uint8_t> FilePayload::encode_complete(const FileCompleteInfo& info) {
    FileCompleteFields fields{};
    fields.transfer_id = info.transfer_id;
    fields.crc32 = info.crc32;

    std::vector<std::uint8_t> payload(sizeof(FileCompleteFields));
    std::memcpy(payload.data(), &fields, sizeof(FileCompleteFields));
    return payload;
}

std::optional<FileCompleteInfo> FilePayload::decode_complete(const std::span<const std::uint8_t> payload) {
    if (payload.size() != sizeof(FileCompleteFields)) {
        return std::nullopt;
    }

    FileCompleteFields fields{};
    std::memcpy(&fields, payload.data(), sizeof(FileCompleteFields));

    FileCompleteInfo info{};
    info.transfer_id = fields.transfer_id;
    info.crc32 = fields.crc32;
    return info;
}

#pragma pack(push, 1)
struct FileStartAckFields {
    std::uint64_t transfer_id{0};
};
#pragma pack(pop)

std::vector<std::uint8_t> FilePayload::encode_start_ack(const FileStartAckInfo& info) {
    FileStartAckFields fields{};
    fields.transfer_id = info.transfer_id;

    std::vector<std::uint8_t> payload(sizeof(FileStartAckFields));
    std::memcpy(payload.data(), &fields, sizeof(FileStartAckFields));
    return payload;
}

std::optional<FileStartAckInfo> FilePayload::decode_start_ack(const std::span<const std::uint8_t> payload) {
    if (payload.size() != sizeof(FileStartAckFields)) {
        return std::nullopt;
    }

    FileStartAckFields fields{};
    std::memcpy(&fields, payload.data(), sizeof(FileStartAckFields));

    FileStartAckInfo info{};
    info.transfer_id = fields.transfer_id;
    return info;
}

}  // namespace protocol
