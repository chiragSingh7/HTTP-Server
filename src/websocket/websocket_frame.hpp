#pragma once

#include "websocket/websocket_types.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace websocket {

struct WebSocketFrame {
    bool fin{true};
    Opcode opcode{Opcode::Text};
    std::vector<std::uint8_t> payload;
};

[[nodiscard]] std::vector<std::uint8_t> encode_server_frame(Opcode opcode,
                                                            std::span<const std::uint8_t> payload,
                                                            bool fin = true);

[[nodiscard]] std::vector<std::uint8_t> encode_server_text(std::string_view text);

[[nodiscard]] std::vector<std::uint8_t> encode_server_pong(std::span<const std::uint8_t> payload);

[[nodiscard]] std::vector<std::uint8_t> encode_server_close(std::uint16_t code = 1000,
                                                            std::string_view reason = {});

}  // namespace websocket
