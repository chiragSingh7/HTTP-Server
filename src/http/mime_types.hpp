#pragma once

#include <string>
#include <string_view>

namespace http {

[[nodiscard]] std::string guess_content_type(std::string_view path);

}  // namespace http
