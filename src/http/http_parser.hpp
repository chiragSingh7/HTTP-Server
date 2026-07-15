#pragma once

#include "http/http_request.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace http {

enum class ParseResult : std::uint8_t {
    Incomplete = 0,
    Complete,
    Error,
};

class HttpParser {
public:
    explicit HttpParser(std::size_t max_header_bytes = 16384,
                        std::size_t max_body_bytes = 1048576);

    ParseResult feed(const char* data, std::size_t length);
    [[nodiscard]] std::optional<HttpRequest> take_request();
    [[nodiscard]] std::string_view error_message() const noexcept { return error_; }
    void reset();

private:
    [[nodiscard]] ParseResult try_parse();

    std::size_t max_header_bytes_;
    std::size_t max_body_bytes_;
    std::string buffer_;
    std::string error_;
    std::optional<HttpRequest> ready_;
};

}  // namespace http
