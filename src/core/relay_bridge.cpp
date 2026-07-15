#include "core/relay_bridge.hpp"

#include "protocol/packet_types.hpp"

namespace core {

bool is_broadcast_packet(const protocol::PacketType type) noexcept {
    using protocol::PacketType;
    switch (type) {
        case PacketType::BroadcastText:
        case PacketType::FileBroadcastStart:
        case PacketType::FileBroadcastChunk:
        case PacketType::FileBroadcastEnd:
        case PacketType::StreamBroadcastStart:
        case PacketType::StreamBroadcastChunk:
        case PacketType::StreamBroadcastEnd:
            return true;
        default:
            return false;
    }
}

bool is_inbound_media_packet(const protocol::PacketType type) noexcept {
    using protocol::PacketType;
    switch (type) {
        case PacketType::FileStart:
        case PacketType::FileChunk:
        case PacketType::FileEnd:
        case PacketType::StreamStart:
        case PacketType::StreamChunk:
        case PacketType::StreamEnd:
            return true;
        default:
            return false;
    }
}

}  // namespace core
