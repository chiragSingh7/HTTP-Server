#include "network/socket_utils.hpp"

namespace network {

bool set_non_blocking(const SOCKET socket) {
    u_long mode = 1;
    return ::ioctlsocket(socket, FIONBIO, &mode) != SOCKET_ERROR;
}

bool is_would_block(const int error_code) noexcept {
    return error_code == WSAEWOULDBLOCK;
}

}  // namespace network
