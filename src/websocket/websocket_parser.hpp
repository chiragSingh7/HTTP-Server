#pragma once

#include "websocket/websocket_frame.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace websocket {

enum class WsParseResult : std::uint8_t {
    Incomplete = 0,
    FrameReady,
    Error,
};

class WebSocketParser {
public:
    explicit WebSocketParser(std::size_t max_frame_size = 1048576);

    WsParseResult feed(const char* data, std::size_t length);
    [[nodiscard]] std::optional<WebSocketFrame> take_frame();
    [[nodiscard]] std::string_view error_message() const noexcept { return error_; }
    void reset();

private:
    [[nodiscard]] WsParseResult try_parse_frame();

    std::size_t max_frame_size_;
    std::vector<std::uint8_t> buffer_;
    std::string error_;
    std::optional<WebSocketFrame> ready_;

    std::vector<std::uint8_t> fragmented_payload_;
    Opcode fragmented_opcode_{Opcode::Text};
    bool fragmented_active_{false};
};

}  // namespace websocket
