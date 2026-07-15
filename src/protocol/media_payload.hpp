#pragma once

#include "protocol/packet_types.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace protocol {

inline constexpr std::uint16_t kMaxStreamMetaLength = 512;

#pragma pack(push, 1)
struct StreamStartFields {
    std::uint64_t stream_id{0};
    std::uint8_t media_type{0};
    std::uint8_t reserved{0};
    std::uint16_t flags{0};
    std::uint32_t timescale{0};
    std::uint16_t meta_length{0};
};
#pragma pack(pop)

inline constexpr std::size_t kStreamStartFieldsSize = sizeof(StreamStartFields);

#pragma pack(push, 1)
struct StreamChunkFields {
    std::uint64_t stream_id{0};
    std::uint64_t timestamp_us{0};
    std::uint32_t sequence{0};
    std::uint32_t data_length{0};
};
#pragma pack(pop)

inline constexpr std::size_t kStreamChunkFieldsSize = sizeof(StreamChunkFields);

#pragma pack(push, 1)
struct StreamEndFields {
    std::uint64_t stream_id{0};
    std::uint32_t final_sequence{0};
    std::uint32_t reserved{0};
};
#pragma pack(pop)

struct StreamStartInfo {
    std::uint64_t stream_id{0};
    MediaType media_type{MediaType::Audio};
    std::uint16_t flags{0};
    std::uint32_t timescale{1'000'000};
    std::string meta;
};

struct StreamChunkInfo {
    std::uint64_t stream_id{0};
    std::uint64_t timestamp_us{0};
    std::uint32_t sequence{0};
    std::span<const std::uint8_t> data;
};

struct StreamEndInfo {
    std::uint64_t stream_id{0};
    std::uint32_t final_sequence{0};
};

class MediaPayload {
public:
    [[nodiscard]] static std::vector<std::uint8_t> encode_start(const StreamStartInfo& info);
    [[nodiscard]] static std::optional<StreamStartInfo> decode_start(std::span<const std::uint8_t> payload);

    [[nodiscard]] static std::vector<std::uint8_t> encode_chunk(const StreamChunkInfo& info);
    [[nodiscard]] static std::optional<StreamChunkInfo> decode_chunk(std::span<const std::uint8_t> payload);

    [[nodiscard]] static std::vector<std::uint8_t> encode_end(const StreamEndInfo& info);
    [[nodiscard]] static std::optional<StreamEndInfo> decode_end(std::span<const std::uint8_t> payload);
};

}  // namespace protocol
