#pragma once

#include <cstdint>
#include <string_view>

namespace http {

enum class HttpMethod : std::uint8_t {
    Unknown = 0,
    Get,
    Head,
    Post,
    Put,
    Delete,
    Options,
};

enum class HttpStatus : std::uint16_t {
    Ok = 200,
    SwitchingProtocols = 101,
    BadRequest = 400,
    NotFound = 404,
    MethodNotAllowed = 405,
    PayloadTooLarge = 413,
    InternalServerError = 500,
};

[[nodiscard]] constexpr std::string_view status_phrase(HttpStatus status) noexcept {
    switch (status) {
        case HttpStatus::Ok:
            return "OK";
        case HttpStatus::SwitchingProtocols:
            return "Switching Protocols";
        case HttpStatus::BadRequest:
            return "Bad Request";
        case HttpStatus::NotFound:
            return "Not Found";
        case HttpStatus::MethodNotAllowed:
            return "Method Not Allowed";
        case HttpStatus::PayloadTooLarge:
            return "Payload Too Large";
        case HttpStatus::InternalServerError:
            return "Internal Server Error";
        default:
            return "Unknown";
    }
}

[[nodiscard]] HttpMethod parse_method(std::string_view method);

[[nodiscard]] constexpr std::string_view method_name(HttpMethod method) noexcept {
    switch (method) {
        case HttpMethod::Get:
            return "GET";
        case HttpMethod::Head:
            return "HEAD";
        case HttpMethod::Post:
            return "POST";
        case HttpMethod::Put:
            return "PUT";
        case HttpMethod::Delete:
            return "DELETE";
        case HttpMethod::Options:
            return "OPTIONS";
        default:
            return "UNKNOWN";
    }
}

}  // namespace http
