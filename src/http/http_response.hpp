#pragma once

#include "http/http_types.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace http {

class HttpResponse {
public:
    HttpResponse& status(HttpStatus code);
    HttpResponse& header(std::string name, std::string value);
    HttpResponse& body(std::string content);
    HttpResponse& body(std::vector<std::uint8_t> content);
    HttpResponse& close_connection();

    [[nodiscard]] std::vector<std::uint8_t> serialize() const;

    static HttpResponse make_error(HttpStatus status, std::string_view message);
    static HttpResponse make_text(HttpStatus status, std::string_view content_type, std::string body);

private:
    HttpStatus status_{HttpStatus::Ok};
    std::unordered_map<std::string, std::string> headers_;
    std::vector<std::uint8_t> body_;
};

}  // namespace http
