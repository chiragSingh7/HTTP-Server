#include "protocol/serializer.hpp"

#include <climits>
#include <cstring>
#include <span>

namespace protocol {

namespace {

bool is_supported_type(const std::uint8_t type) noexcept {
    switch (static_cast<PacketType>(type)) {
        case PacketType::Ping:
        case PacketType::Pong:
        case PacketType::Text:
        case PacketType::BroadcastText:
        case PacketType::FileStart:
        case PacketType::FileChunk:
        case PacketType::FileEnd:
        case PacketType::FileBroadcastStart:
        case PacketType::FileBroadcastChunk:
        case PacketType::FileBroadcastEnd:
        case PacketType::StreamStart:
        case PacketType::StreamChunk:
        case PacketType::StreamEnd:
        case PacketType::StreamBroadcastStart:
        case PacketType::StreamBroadcastChunk:
        case PacketType::StreamBroadcastEnd:
        case PacketType::Error:
            return true;
        default:
            return false;
    }
}

}  // namespace

std::vector<std::uint8_t> Serializer::serialize(const Packet& packet) {
    const auto& header = packet.header();
    const auto& payload = packet.payload();

    std::vector<std::uint8_t> frame;
    frame.resize(kHeaderSize + payload.size());

    std::memcpy(frame.data(), &header, kHeaderSize);
    if (!payload.empty()) {
        std::memcpy(frame.data() + kHeaderSize, payload.data(), payload.size());
    }

    return frame;
}

SerializeError Serializer::validate_frame(const std::span<const std::uint8_t> buffer,
                                          const std::size_t max_payload_size) {
    if (buffer.size() < kHeaderSize) {
        return SerializeError::BufferTooSmall;
    }

    PacketHeader header{};
    std::memcpy(&header, buffer.data(), kHeaderSize);

    if (!is_valid_header(header)) {
        return SerializeError::InvalidMagic;
    }

    if (!is_supported_type(header.type)) {
        return SerializeError::InvalidType;
    }

    if (header.payload_size > max_payload_size) {
        return SerializeError::PayloadTooLarge;
    }

    if (buffer.size() < kHeaderSize + header.payload_size) {
        return SerializeError::BufferTooSmall;
    }

    return SerializeError::None;
}

std::optional<Packet> Serializer::deserialize(const std::span<const std::uint8_t> buffer) {
    const SerializeError err = validate_frame(buffer, UINT32_MAX);
    if (err == SerializeError::BufferTooSmall) {
        return std::nullopt;
    }
    if (err != SerializeError::None) {
        return std::nullopt;
    }

    PacketHeader header{};
    std::memcpy(&header, buffer.data(), kHeaderSize);

    const std::size_t payload_size = header.payload_size;
    std::vector<std::uint8_t> payload(payload_size);
    if (payload_size > 0) {
        std::memcpy(payload.data(), buffer.data() + kHeaderSize, payload_size);
    }

    Packet packet(static_cast<PacketType>(header.type), header.source_id, std::move(payload));
    packet.set_flags(header.flags);
    return packet;
}

}  // namespace protocol
