#pragma once

#include <cstdint>
#include <string>
#include <span>
#include <vector>

namespace websocket {

[[nodiscard]] std::string base64_encode(std::span<const std::uint8_t> input);

}  // namespace websocket
