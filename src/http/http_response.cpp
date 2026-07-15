#include "http/http_response.hpp"

#include <cctype>
#include <format>

namespace http {

namespace {

std::string to_lower(std::string value) {
    for (char& ch : value) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
}

}  // namespace

HttpResponse& HttpResponse::status(const HttpStatus code) {
    status_ = code;
    return *this;
}

HttpResponse& HttpResponse::header(std::string name, std::string value) {
    headers_[to_lower(std::move(name))] = std::move(value);
    return *this;
}

HttpResponse& HttpResponse::body(std::string content) {
    body_.assign(content.begin(), content.end());
    return *this;
}

HttpResponse& HttpResponse::body(std::vector<std::uint8_t> content) {
    body_ = std::move(content);
    return *this;
}

HttpResponse& HttpResponse::close_connection() {
    return header("Connection", "close");
}

std::vector<std::uint8_t> HttpResponse::serialize() const {
    std::string output;
    output.reserve(256 + body_.size());

    output += std::format("HTTP/1.1 {} {}\r\n",
                          static_cast<int>(status_),
                          status_phrase(status_));

    auto headers = headers_;
    if (!headers.contains("content-length")) {
        headers["content-length"] = std::to_string(body_.size());
    }
    if (!headers.contains("server")) {
        headers["server"] = "RealtimeServer/0.1";
    }
    if (!headers.contains("date")) {
        headers["date"] = "Tue, 26 May 2026 00:00:00 GMT";
    }

    for (const auto& [name, value] : headers) {
        output += name;
        output += ": ";
        output += value;
        output += "\r\n";
    }

    output += "\r\n";

    std::vector<std::uint8_t> bytes(output.begin(), output.end());
    bytes.insert(bytes.end(), body_.begin(), body_.end());
    return bytes;
}

HttpResponse HttpResponse::make_error(const HttpStatus status, const std::string_view message) {
    const std::string body = std::format(
        "<!DOCTYPE html><html><head><title>{}</title></head>"
        "<body><h1>{}</h1><p>{}</p></body></html>",
        static_cast<int>(status),
        status_phrase(status),
        message);

    return HttpResponse{}
        .status(status)
        .header("Content-Type", "text/html; charset=utf-8")
        .close_connection()
        .body(body);
}

HttpResponse HttpResponse::make_text(const HttpStatus status,
                                     const std::string_view content_type,
                                     std::string body) {
    return HttpResponse{}
        .status(status)
        .header("Content-Type", std::string(content_type))
        .close_connection()
        .body(std::move(body));
}

}  // namespace http
