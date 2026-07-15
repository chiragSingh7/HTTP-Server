#pragma once

#include <cstdint>
#include <string_view>

namespace websocket {

inline constexpr std::string_view kGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";

enum class Opcode : std::uint8_t {
    Continuation = 0x0,
    Text = 0x1,
    Binary = 0x2,
    Close = 0x8,
    Ping = 0x9,
    Pong = 0xA,
};

[[nodiscard]] constexpr bool is_control_opcode(Opcode opcode) noexcept {
    return opcode == Opcode::Close || opcode == Opcode::Ping || opcode == Opcode::Pong;
}

[[nodiscard]] constexpr std::string_view opcode_name(Opcode opcode) noexcept {
    switch (opcode) {
        case Opcode::Text:
            return "text";
        case Opcode::Binary:
            return "binary";
        case Opcode::Close:
            return "close";
        case Opcode::Ping:
            return "ping";
        case Opcode::Pong:
            return "pong";
        case Opcode::Continuation:
            return "continuation";
        default:
            return "unknown";
    }
}

}  // namespace websocket
