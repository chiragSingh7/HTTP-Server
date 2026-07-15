#include "websocket/websocket_parser.hpp"

#include <cstring>
#include <format>

namespace websocket {

WebSocketParser::WebSocketParser(const std::size_t max_frame_size) : max_frame_size_(max_frame_size) {}

WsParseResult WebSocketParser::feed(const char* data, const std::size_t length) {
    if (!error_.empty()) {
        return WsParseResult::Error;
    }

    buffer_.insert(buffer_.end(), data, data + length);
    if (buffer_.size() > max_frame_size_ * 4) {
        error_ = "WebSocket read buffer exceeded";
        return WsParseResult::Error;
    }

    WsParseResult result = WsParseResult::Incomplete;
    while (true) {
        const auto step = try_parse_frame();
        if (step == WsParseResult::Error) {
            return WsParseResult::Error;
        }
        if (step == WsParseResult::FrameReady) {
            result = WsParseResult::FrameReady;
            continue;
        }
        break;
    }

    return result;
}

std::optional<WebSocketFrame> WebSocketParser::take_frame() {
    if (!ready_.has_value()) {
        return std::nullopt;
    }
    auto frame = std::move(*ready_);
    ready_.reset();
    return frame;
}

void WebSocketParser::reset() {
    buffer_.clear();
    error_.clear();
    ready_.reset();
    fragmented_payload_.clear();
    fragmented_active_ = false;
}

WsParseResult WebSocketParser::try_parse_frame() {
    if (buffer_.size() < 2) {
        return WsParseResult::Incomplete;
    }

    const std::uint8_t b0 = buffer_[0];
    const std::uint8_t b1 = buffer_[1];

    const bool fin = (b0 & 0x80) != 0;
    const auto opcode = static_cast<Opcode>(b0 & 0x0F);
    const bool masked = (b1 & 0x80) != 0;

    if (!masked) {
        error_ = "Client frames must be masked";
        return WsParseResult::Error;
    }

    std::uint64_t payload_len = b1 & 0x7F;
    std::size_t header_size = 2;

    if (payload_len == 126) {
        if (buffer_.size() < 4) {
            return WsParseResult::Incomplete;
        }
        payload_len = (static_cast<std::uint64_t>(buffer_[2]) << 8) |
                      static_cast<std::uint64_t>(buffer_[3]);
        header_size = 4;
    } else if (payload_len == 127) {
        if (buffer_.size() < 10) {
            return WsParseResult::Incomplete;
        }
        payload_len = 0;
        for (std::size_t i = 0; i < 8; ++i) {
            payload_len = (payload_len << 8) | buffer_[2 + i];
        }
        header_size = 10;
    }

    if (payload_len > max_frame_size_) {
        error_ = std::format("WebSocket frame too large ({})", payload_len);
        return WsParseResult::Error;
    }

    const std::size_t frame_size = header_size + 4 + static_cast<std::size_t>(payload_len);
    if (buffer_.size() < frame_size) {
        return WsParseResult::Incomplete;
    }

    const std::uint8_t mask_key[4] = {
        buffer_[header_size],
        buffer_[header_size + 1],
        buffer_[header_size + 2],
        buffer_[header_size + 3],
    };

    WebSocketFrame frame;
    frame.fin = fin;
    frame.opcode = opcode;
    frame.payload.resize(static_cast<std::size_t>(payload_len));

    const std::size_t payload_offset = header_size + 4;
    for (std::size_t i = 0; i < frame.payload.size(); ++i) {
        frame.payload[i] = buffer_[payload_offset + i] ^ mask_key[i % 4];
    }

    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(frame_size));

    if (opcode == Opcode::Continuation) {
        if (!fragmented_active_) {
            error_ = "Unexpected continuation frame";
            return WsParseResult::Error;
        }
        fragmented_payload_.insert(fragmented_payload_.end(),
                                   frame.payload.begin(),
                                   frame.payload.end());
        if (fin) {
            frame.opcode = fragmented_opcode_;
            frame.payload = std::move(fragmented_payload_);
            fragmented_payload_.clear();
            fragmented_active_ = false;
            ready_ = std::move(frame);
            return WsParseResult::FrameReady;
        }
        return WsParseResult::Incomplete;
    }

    if (!fin && !is_control_opcode(opcode)) {
        fragmented_active_ = true;
        fragmented_opcode_ = opcode;
        fragmented_payload_ = std::move(frame.payload);
        return WsParseResult::Incomplete;
    }

    ready_ = std::move(frame);
    return WsParseResult::FrameReady;
}

}  // namespace websocket
