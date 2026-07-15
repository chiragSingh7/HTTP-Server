#pragma once

#include "protocol/packet.hpp"

namespace core {

[[nodiscard]] bool is_broadcast_packet(protocol::PacketType type) noexcept;

[[nodiscard]] bool is_inbound_media_packet(protocol::PacketType type) noexcept;

}  // namespace core
