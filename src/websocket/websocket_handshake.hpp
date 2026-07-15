#pragma once

#include "http/http_request.hpp"
#include "http/http_response.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace websocket {

struct HandshakeRequest {
    std::string sec_key;
};

[[nodiscard]] std::optional<HandshakeRequest> parse_upgrade_request(const http::HttpRequest& request);

[[nodiscard]] std::string compute_accept_key(std::string_view sec_websocket_key);

[[nodiscard]] http::HttpResponse make_upgrade_response(std::string_view sec_websocket_key);

}  // namespace websocket
