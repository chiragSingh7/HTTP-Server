#include "http/http_types.hpp"

#include <algorithm>

namespace http {

HttpMethod parse_method(const std::string_view method) {
    if (method == "GET") {
        return HttpMethod::Get;
    }
    if (method == "HEAD") {
        return HttpMethod::Head;
    }
    if (method == "POST") {
        return HttpMethod::Post;
    }
    if (method == "PUT") {
        return HttpMethod::Put;
    }
    if (method == "DELETE") {
        return HttpMethod::Delete;
    }
    if (method == "OPTIONS") {
        return HttpMethod::Options;
    }
    return HttpMethod::Unknown;
}

}  // namespace http
