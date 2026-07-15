#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>

namespace network {

[[nodiscard]] bool set_non_blocking(SOCKET socket);
[[nodiscard]] bool is_would_block(int error_code) noexcept;

}  // namespace network
