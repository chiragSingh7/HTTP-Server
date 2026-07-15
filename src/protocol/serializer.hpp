#pragma once

#include "protocol/packet.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace protocol {

enum class SerializeError {
    None = 0,
    BufferTooSmall,
    InvalidMagic,
    InvalidVersion,
    InvalidType,
    PayloadTooLarge,
    PayloadSizeMismatch,
};

class Serializer {
public:
    [[nodiscard]] static std::vector<std::uint8_t> serialize(const Packet& packet);
    [[nodiscard]] static std::optional<Packet> deserialize(std::span<const std::uint8_t> buffer);
    [[nodiscard]] static SerializeError validate_frame(std::span<const std::uint8_t> buffer,
                                                       std::size_t max_payload_size);
};

}  // namespace protocol
