#include "protocol/packet.hpp"

#include <algorithm>

namespace protocol {

Packet::Packet(const PacketType type,
               const std::uint64_t source_id,
               std::vector<std::uint8_t> payload)
    : payload_(std::move(payload)) {
    header_.type = static_cast<std::uint8_t>(type);
    header_.source_id = source_id;
    sync_header_sizes();
}

void Packet::set_payload(std::vector<std::uint8_t> payload) {
    payload_ = std::move(payload);
    sync_header_sizes();
}

void Packet::set_payload(const std::string_view text) {
    payload_.assign(text.begin(), text.end());
    sync_header_sizes();
}

void Packet::sync_header_sizes() {
    header_.payload_size = static_cast<std::uint32_t>(payload_.size());
}

std::string Packet::payload_as_string() const {
    return std::string(payload_.begin(), payload_.end());
}

Packet Packet::make_text(const std::string_view text, const std::uint64_t source_id) {
    Packet packet(PacketType::Text, source_id, {});
    packet.set_payload(text);
    return packet;
}

Packet Packet::make_broadcast_text(const std::uint64_t source_id, const std::string_view text) {
    Packet packet(PacketType::BroadcastText, source_id, {});
    packet.set_payload(text);
    return packet;
}

Packet Packet::make_pong() {
    return Packet(PacketType::Pong, 0, {});
}

Packet Packet::make_error(const std::string_view message) {
    Packet packet(PacketType::Error, 0, {});
    packet.set_payload(message);
    return packet;
}

}  // namespace protocol
