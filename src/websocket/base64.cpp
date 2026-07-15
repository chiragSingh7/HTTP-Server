#include "websocket/base64.hpp"

namespace websocket {

namespace {

constexpr char kAlphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

}  // namespace

std::string base64_encode(const std::span<const std::uint8_t> input) {
    if (input.empty()) {
        return {};
    }

    std::string output;
    output.reserve(((input.size() + 2) / 3) * 4);

    std::size_t i = 0;
    while (i + 2 < input.size()) {
        const std::uint32_t triple =
            (static_cast<std::uint32_t>(input[i]) << 16) |
            (static_cast<std::uint32_t>(input[i + 1]) << 8) |
            static_cast<std::uint32_t>(input[i + 2]);

        output.push_back(kAlphabet[(triple >> 18) & 0x3F]);
        output.push_back(kAlphabet[(triple >> 12) & 0x3F]);
        output.push_back(kAlphabet[(triple >> 6) & 0x3F]);
        output.push_back(kAlphabet[triple & 0x3F]);
        i += 3;
    }

    const std::size_t remaining = input.size() - i;
    if (remaining == 1) {
        const std::uint32_t triple = static_cast<std::uint32_t>(input[i]) << 16;
        output.push_back(kAlphabet[(triple >> 18) & 0x3F]);
        output.push_back(kAlphabet[(triple >> 12) & 0x3F]);
        output.push_back('=');
        output.push_back('=');
    } else if (remaining == 2) {
        const std::uint32_t triple =
            (static_cast<std::uint32_t>(input[i]) << 16) |
            (static_cast<std::uint32_t>(input[i + 1]) << 8);
        output.push_back(kAlphabet[(triple >> 18) & 0x3F]);
        output.push_back(kAlphabet[(triple >> 12) & 0x3F]);
        output.push_back(kAlphabet[(triple >> 6) & 0x3F]);
        output.push_back('=');
    }

    return output;
}

}  // namespace websocket
