#include "protocol/media_payload.hpp"

#include <cstring>

namespace protocol {

namespace {

bool valid_media_type(const std::uint8_t value) noexcept {
    return value == static_cast<std::uint8_t>(MediaType::Audio) ||
           value == static_cast<std::uint8_t>(MediaType::Video);
}

bool valid_meta_length(const std::uint16_t len) noexcept {
    return len <= kMaxStreamMetaLength;
}

}  // namespace

std::vector<std::uint8_t> MediaPayload::encode_start(const StreamStartInfo& info) {
    StreamStartFields fields{};
    fields.stream_id = info.stream_id;
    fields.media_type = static_cast<std::uint8_t>(info.media_type);
    fields.flags = info.flags;
    fields.timescale = info.timescale;
    fields.meta_length = static_cast<std::uint16_t>(info.meta.size());

    std::vector<std::uint8_t> payload(kStreamStartFieldsSize + info.meta.size());
    std::memcpy(payload.data(), &fields, kStreamStartFieldsSize);
    if (!info.meta.empty()) {
        std::memcpy(payload.data() + kStreamStartFieldsSize, info.meta.data(), info.meta.size());
    }
    return payload;
}

std::optional<StreamStartInfo> MediaPayload::decode_start(
    const std::span<const std::uint8_t> payload) {
    if (payload.size() < kStreamStartFieldsSize) {
        return std::nullopt;
    }

    StreamStartFields fields{};
    std::memcpy(&fields, payload.data(), kStreamStartFieldsSize);

    if (!valid_media_type(fields.media_type) || !valid_meta_length(fields.meta_length)) {
        return std::nullopt;
    }

    const std::size_t expected = kStreamStartFieldsSize + fields.meta_length;
    if (payload.size() != expected) {
        return std::nullopt;
    }

    StreamStartInfo info{};
    info.stream_id = fields.stream_id;
    info.media_type = static_cast<MediaType>(fields.media_type);
    info.flags = fields.flags;
    info.timescale = fields.timescale;
    info.meta.assign(reinterpret_cast<const char*>(payload.data() + kStreamStartFieldsSize),
                     fields.meta_length);
    return info;
}

std::vector<std::uint8_t> MediaPayload::encode_chunk(const StreamChunkInfo& info) {
    StreamChunkFields fields{};
    fields.stream_id = info.stream_id;
    fields.timestamp_us = info.timestamp_us;
    fields.sequence = info.sequence;
    fields.data_length = static_cast<std::uint32_t>(info.data.size());

    std::vector<std::uint8_t> payload(kStreamChunkFieldsSize + info.data.size());
    std::memcpy(payload.data(), &fields, kStreamChunkFieldsSize);
    if (!info.data.empty()) {
        std::memcpy(payload.data() + kStreamChunkFieldsSize, info.data.data(), info.data.size());
    }
    return payload;
}

std::optional<StreamChunkInfo> MediaPayload::decode_chunk(
    const std::span<const std::uint8_t> payload) {
    if (payload.size() < kStreamChunkFieldsSize) {
        return std::nullopt;
    }

    StreamChunkFields fields{};
    std::memcpy(&fields, payload.data(), kStreamChunkFieldsSize);

    const std::size_t expected = kStreamChunkFieldsSize + fields.data_length;
    if (payload.size() != expected) {
        return std::nullopt;
    }

    StreamChunkInfo info{};
    info.stream_id = fields.stream_id;
    info.timestamp_us = fields.timestamp_us;
    info.sequence = fields.sequence;
    info.data = std::span<const std::uint8_t>(payload.data() + kStreamChunkFieldsSize,
                                              fields.data_length);
    return info;
}

std::vector<std::uint8_t> MediaPayload::encode_end(const StreamEndInfo& info) {
    StreamEndFields fields{};
    fields.stream_id = info.stream_id;
    fields.final_sequence = info.final_sequence;

    std::vector<std::uint8_t> payload(sizeof(StreamEndFields));
    std::memcpy(payload.data(), &fields, sizeof(StreamEndFields));
    return payload;
}

std::optional<StreamEndInfo> MediaPayload::decode_end(const std::span<const std::uint8_t> payload) {
    if (payload.size() != sizeof(StreamEndFields)) {
        return std::nullopt;
    }

    StreamEndFields fields{};
    std::memcpy(&fields, payload.data(), sizeof(StreamEndFields));

    StreamEndInfo info{};
    info.stream_id = fields.stream_id;
    info.final_sequence = fields.final_sequence;
    return info;
}

}  // namespace protocol
