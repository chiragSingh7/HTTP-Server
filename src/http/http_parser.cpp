#include "http/http_parser.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>

namespace http {

namespace {

std::string trim(std::string_view value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) {
        value.remove_prefix(1);
    }
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) {
        value.remove_suffix(1);
    }
    return std::string(value);
}

std::string to_lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

bool split_once(std::string_view input, char delim, std::string_view& left, std::string_view& right) {
    const auto pos = input.find(delim);
    if (pos == std::string_view::npos) {
        return false;
    }
    left = input.substr(0, pos);
    right = input.substr(pos + 1);
    return true;
}

}  // namespace

HttpParser::HttpParser(const std::size_t max_header_bytes, const std::size_t max_body_bytes)
    : max_header_bytes_(max_header_bytes), max_body_bytes_(max_body_bytes) {}

ParseResult HttpParser::feed(const char* data, const std::size_t length) {
    if (error_.empty() == false) {
        return ParseResult::Error;
    }

    buffer_.append(data, length);
    if (buffer_.size() > max_header_bytes_ + max_body_bytes_) {
        error_ = "Request too large";
        return ParseResult::Error;
    }

    return try_parse();
}

std::optional<HttpRequest> HttpParser::take_request() {
    if (!ready_.has_value()) {
        return std::nullopt;
    }
    auto request = std::move(*ready_);
    ready_.reset();
    return request;
}

void HttpParser::reset() {
    buffer_.clear();
    error_.clear();
    ready_.reset();
}

ParseResult HttpParser::try_parse() {
    const auto header_end = buffer_.find("\r\n\r\n");
    if (header_end == std::string::npos) {
        if (buffer_.size() > max_header_bytes_) {
            error_ = "Header section too large";
            return ParseResult::Error;
        }
        return ParseResult::Incomplete;
    }

    const std::string_view header_block(buffer_.data(), header_end);
    std::size_t line_start = 0;
    bool first_line = true;
    HttpRequest request;

    while (line_start < header_block.size()) {
        const auto line_end = header_block.find("\r\n", line_start);
        const std::string_view line =
            line_end == std::string_view::npos
                ? header_block.substr(line_start)
                : header_block.substr(line_start, line_end - line_start);

        if (!line.empty()) {
            if (first_line) {
                std::string_view remainder = line;
                std::string_view method;
                std::string_view target;
                std::string_view version;
                if (!split_once(remainder, ' ', method, remainder) ||
                    !split_once(remainder, ' ', target, version)) {
                    error_ = "Malformed request line";
                    return ParseResult::Error;
                }

                request.method_raw = trim(method);
                request.method = parse_method(request.method_raw);
                request.target = trim(target);
                request.version = trim(version);
                first_line = false;
            } else {
                const auto colon = line.find(':');
                if (colon == std::string_view::npos) {
                    error_ = "Malformed header";
                    return ParseResult::Error;
                }

                std::string name = to_lower(trim(line.substr(0, colon)));
                std::string value = trim(line.substr(colon + 1));
                request.headers.emplace(std::move(name), std::move(value));
            }
        }

        if (line_end == std::string_view::npos) {
            break;
        }
        line_start = line_end + 2;
    }

    if (request.method == HttpMethod::Unknown || request.target.empty()) {
        error_ = "Unsupported or invalid request line";
        return ParseResult::Error;
    }

    std::size_t content_length = 0;
    const auto cl_it = request.headers.find("content-length");
    if (cl_it != request.headers.end()) {
        const std::string_view cl_value = cl_it->second;
        const auto parsed = std::from_chars(cl_value.data(),
                                            cl_value.data() + cl_value.size(),
                                            content_length);
        if (parsed.ec != std::errc{} || parsed.ptr != cl_value.data() + cl_value.size()) {
            error_ = "Invalid Content-Length";
            return ParseResult::Error;
        }
        if (content_length > max_body_bytes_) {
            error_ = "Body too large";
            return ParseResult::Error;
        }
    }

    const std::size_t total_size = header_end + 4 + content_length;
    if (buffer_.size() < total_size) {
        return ParseResult::Incomplete;
    }

    if (content_length > 0) {
        request.body.assign(buffer_.begin() + static_cast<std::ptrdiff_t>(header_end + 4),
                            buffer_.begin() + static_cast<std::ptrdiff_t>(total_size));
    }

    buffer_.erase(0, total_size);
    ready_ = std::move(request);

    if (!buffer_.empty()) {
        const auto next = try_parse();
        if (next == ParseResult::Error) {
            return ParseResult::Error;
        }
    }

    return ParseResult::Complete;
}

}  // namespace http
