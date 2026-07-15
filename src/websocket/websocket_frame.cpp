#include "websocket/websocket_frame.hpp"

#include <cstring>
#include <stdexcept>

namespace websocket {

namespace {

void append_uint16_be(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

}  // namespace

std::vector<std::uint8_t> encode_server_frame(const Opcode opcode,
                                              const std::span<const std::uint8_t> payload,
                                              const bool fin) {
    std::vector<std::uint8_t> frame;
    frame.reserve(14 + payload.size());

    const std::uint8_t b0 =
        static_cast<std::uint8_t>((fin ? 0x80 : 0x00) | (static_cast<std::uint8_t>(opcode) & 0x0F));
    frame.push_back(b0);

    const std::size_t len = payload.size();
    if (len <= 125) {
        frame.push_back(static_cast<std::uint8_t>(len));
    } else if (len <= 0xFFFF) {
        frame.push_back(126);
        append_uint16_be(frame, static_cast<std::uint16_t>(len));
    } else {
        frame.push_back(127);
        for (int shift = 56; shift >= 0; shift -= 8) {
            frame.push_back(static_cast<std::uint8_t>((len >> shift) & 0xFF));
        }
    }

    frame.insert(frame.end(), payload.begin(), payload.end());
    return frame;
}

std::vector<std::uint8_t> encode_server_text(const std::string_view text) {
    return encode_server_frame(Opcode::Text,
                               std::span<const std::uint8_t>(
                                   reinterpret_cast<const std::uint8_t*>(text.data()),
                                   text.size()));
}

std::vector<std::uint8_t> encode_server_pong(const std::span<const std::uint8_t> payload) {
    if (payload.size() > 125) {
        throw std::runtime_error("Pong payload too large");
    }
    return encode_server_frame(Opcode::Pong, payload);
}

std::vector<std::uint8_t> encode_server_close(const std::uint16_t code, const std::string_view reason) {
    std::vector<std::uint8_t> payload;
    payload.reserve(2 + reason.size());
    append_uint16_be(payload, code);
    payload.insert(payload.end(), reason.begin(), reason.end());
    return encode_server_frame(Opcode::Close, payload);
}

}  // namespace websocket
