#include "http/static_file_handler.hpp"

#include "http/mime_types.hpp"

#include <fstream>
#include <format>
#include <system_error>

namespace http {

StaticFileHandler::StaticFileHandler(std::filesystem::path document_root)
    : document_root_(std::move(document_root)) {
    document_root_ = document_root_.lexically_normal();
}

std::filesystem::path StaticFileHandler::resolve_path(const std::string_view target) const {
    std::string path = std::string(target);

    const auto query = path.find('?');
    if (query != std::string::npos) {
        path.resize(query);
    }

    if (path.empty() || path == "/") {
        path = "/index.html";
    }

    if (path.front() == '/') {
        path.erase(path.begin());
    }

    std::filesystem::path relative(path);
    for (const auto& part : relative) {
        if (part == "..") {
            return {};
        }
    }

    std::filesystem::path resolved = document_root_ / relative;

    std::error_code ec;
    const auto root_canon = std::filesystem::weakly_canonical(document_root_, ec);
    if (ec) {
        return {};
    }

    const auto file_canon = std::filesystem::weakly_canonical(resolved, ec);
    if (ec) {
        return {};
    }

    const std::string root_str = root_canon.string();
    const std::string file_str = file_canon.string();
    if (file_str.size() < root_str.size() || file_str.compare(0, root_str.size(), root_str) != 0) {
        return {};
    }

    return file_canon;
}

HttpResponse StaticFileHandler::handle(const HttpRequest& request) const {
    if (request.method != HttpMethod::Get && request.method != HttpMethod::Head) {
        return HttpResponse::make_error(HttpStatus::MethodNotAllowed,
                                        std::format("{} is not supported", request.method_raw));
    }

    const std::filesystem::path file_path = resolve_path(request.target);
    if (file_path.empty()) {
        return HttpResponse::make_error(HttpStatus::BadRequest, "Invalid path");
    }

    if (!std::filesystem::exists(file_path) || !std::filesystem::is_regular_file(file_path)) {
        return HttpResponse::make_error(HttpStatus::NotFound, "Resource not found");
    }

    std::ifstream input(file_path, std::ios::binary);
    if (!input) {
        return HttpResponse::make_error(HttpStatus::InternalServerError, "Failed to open file");
    }

    const auto file_size = std::filesystem::file_size(file_path);
    std::vector<std::uint8_t> bytes;
    if (request.method == HttpMethod::Get) {
        bytes.resize(file_size);
        if (file_size > 0) {
            input.read(reinterpret_cast<char*>(bytes.data()),
                       static_cast<std::streamsize>(file_size));
            if (!input) {
                return HttpResponse::make_error(HttpStatus::InternalServerError,
                                                "Failed to read file");
            }
        }
    }

    HttpResponse response;
    response.status(HttpStatus::Ok)
        .header("Content-Type", guess_content_type(file_path.string()))
        .header("Accept-Ranges", "bytes")
        .header("Cache-Control", "no-cache");

    if (request.keep_alive()) {
        response.header("Connection", "keep-alive");
    } else {
        response.close_connection();
    }

    if (request.method == HttpMethod::Head) {
        response.header("Content-Length", std::to_string(file_size));
        return response;
    }

    response.body(std::move(bytes));
    return response;
}

}  // namespace http
