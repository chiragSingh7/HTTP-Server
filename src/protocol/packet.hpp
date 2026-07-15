#pragma once

#include "protocol/packet_header.hpp"
#include "protocol/packet_types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace protocol {

class Packet {
public:
    Packet() = default;

    Packet(PacketType type, std::uint64_t source_id, std::vector<std::uint8_t> payload);

    [[nodiscard]] PacketType type() const noexcept {
        return static_cast<PacketType>(header_.type);
    }

    [[nodiscard]] std::uint16_t flags() const noexcept { return header_.flags; }
    [[nodiscard]] std::uint64_t source_id() const noexcept { return header_.source_id; }
    [[nodiscard]] const PacketHeader& header() const noexcept { return header_; }
    [[nodiscard]] const std::vector<std::uint8_t>& payload() const noexcept { return payload_; }

    [[nodiscard]] std::size_t frame_size() const noexcept {
        return kHeaderSize + payload_.size();
    }

    void set_type(PacketType type) noexcept {
        header_.type = static_cast<std::uint8_t>(type);
    }

    void set_flags(std::uint16_t flags) noexcept { header_.flags = flags; }
    void set_source_id(std::uint64_t source_id) noexcept { header_.source_id = source_id; }

    void set_payload(std::vector<std::uint8_t> payload);
    void set_payload(std::string_view text);

    [[nodiscard]] std::string payload_as_string() const;

    [[nodiscard]] static Packet make_text(std::string_view text, std::uint64_t source_id = 0);
    [[nodiscard]] static Packet make_broadcast_text(std::uint64_t source_id, std::string_view text);
    [[nodiscard]] static Packet make_pong();
    [[nodiscard]] static Packet make_error(std::string_view message);

private:
    void sync_header_sizes();

    PacketHeader header_{};
    std::vector<std::uint8_t> payload_;
};

}  // namespace protocol
