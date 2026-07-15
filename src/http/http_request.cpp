#include "http/http_request.hpp"

#include <algorithm>
#include <cctype>

namespace http {

namespace {

std::string to_lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

}  // namespace

bool HttpRequest::keep_alive() const {
    const auto it = headers.find("connection");
    if (it == headers.end()) {
        return version == "HTTP/1.1";
    }
    const std::string lowered = to_lower(it->second);
    if (lowered == "close") {
        return false;
    }
    if (lowered == "keep-alive") {
        return true;
    }
    return version == "HTTP/1.1";
}

std::string_view HttpRequest::header(const std::string_view name) const {
    const std::string key = to_lower(std::string(name));
    const auto it = headers.find(key);
    if (it == headers.end()) {
        return {};
    }
    return it->second;
}

}  // namespace http
