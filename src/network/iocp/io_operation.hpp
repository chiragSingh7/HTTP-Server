#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>

#include <cstdint>
#include <vector>

namespace network {

enum class IoOpType : std::uint8_t {
    Recv = 1,
    Send = 2,
};

struct IoOperation {
    OVERLAPPED overlapped{};
    IoOpType type{IoOpType::Recv};
    WSABUF buffer{};
    std::vector<std::uint8_t> storage;
    std::size_t bytes_transferred{0};
};

[[nodiscard]] inline IoOperation* operation_from_overlapped(OVERLAPPED* overlapped) noexcept {
    return reinterpret_cast<IoOperation*>(overlapped);
}

}  // namespace network
