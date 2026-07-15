#pragma once

#include "protocol/packet_types.hpp"

#include <cstddef>
#include <cstdint>

namespace protocol {

#pragma pack(push, 1)
struct PacketHeader {
    std::uint32_t magic{kMagic};
    std::uint8_t version{kVersion};
    std::uint8_t type{0};
    std::uint16_t flags{0};
    std::uint32_t payload_size{0};
    std::uint64_t source_id{0};
};
#pragma pack(pop)

inline constexpr std::size_t kHeaderSize = sizeof(PacketHeader);

[[nodiscard]] inline bool is_valid_header(const PacketHeader& header) noexcept {
    return header.magic == kMagic && header.version == kVersion;
}

}  // namespace protocol
