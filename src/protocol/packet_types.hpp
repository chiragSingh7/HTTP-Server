#pragma once

#include <cstdint>

namespace protocol {

inline constexpr std::uint32_t kMagic = 0x31535452u;  // wire: 'R''T''S''1'
inline constexpr std::uint8_t kVersion = 1;

enum class PacketType : std::uint8_t {
    Ping = 0x01,
    Pong = 0x02,
    Text = 0x10,
    BroadcastText = 0x11,

    FileStart = 0x20,
    FileChunk = 0x21,
    FileEnd = 0x22,
    FileBroadcastStart = 0x23,
    FileBroadcastChunk = 0x24,
    FileBroadcastEnd = 0x25,
    FileChunkAck = 0x26,      // server -> uploader only
    FileMissing = 0x27,       // server -> uploader: selective retransmit list
    FileComplete = 0x28,      // server -> uploader: transfer verified
    FileStartAck = 0x29,      // server -> uploader: ready for chunks

    StreamStart = 0x30,
    StreamChunk = 0x31,
    StreamEnd = 0x32,
    StreamBroadcastStart = 0x33,
    StreamBroadcastChunk = 0x34,
    StreamBroadcastEnd = 0x35,

    Error = 0xFF,
};

enum PacketFlags : std::uint16_t {
    None = 0,
};

enum class MediaType : std::uint8_t {
    Audio = 1,
    Video = 2,
};

}  // namespace protocol
