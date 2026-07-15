#pragma once

#include "http/http_request.hpp"
#include "http/http_response.hpp"

#include <filesystem>
#include <string>

namespace http {

class StaticFileHandler {
public:
    explicit StaticFileHandler(std::filesystem::path document_root);

    [[nodiscard]] HttpResponse handle(const HttpRequest& request) const;

private:
    [[nodiscard]] std::filesystem::path resolve_path(std::string_view target) const;

    std::filesystem::path document_root_;
};

}  // namespace http
