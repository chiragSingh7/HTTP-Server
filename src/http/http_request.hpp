#pragma once

#include "http/http_types.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace http {

struct HttpRequest {
    HttpMethod method{HttpMethod::Unknown};
    std::string method_raw;
    std::string target;
    std::string version;
    std::unordered_map<std::string, std::string> headers;
    std::vector<std::uint8_t> body;

    [[nodiscard]] bool keep_alive() const;
    [[nodiscard]] std::string_view header(std::string_view name) const;
};

}  // namespace http
