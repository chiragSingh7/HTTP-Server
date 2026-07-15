#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>

namespace network {

class Socket {
public:
    Socket() = default;
    explicit Socket(SOCKET handle) : handle_(handle) {}

    Socket(Socket&& other) noexcept : handle_(other.handle_) {
        other.handle_ = INVALID_SOCKET;
    }

    Socket& operator=(Socket&& other) noexcept {
        if (this != &other) {
            close();
            handle_ = other.handle_;
            other.handle_ = INVALID_SOCKET;
        }
        return *this;
    }

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    ~Socket() { close(); }

    [[nodiscard]] SOCKET get() const { return handle_; }
    [[nodiscard]] bool valid() const { return handle_ != INVALID_SOCKET; }

    SOCKET release() {
        SOCKET tmp = handle_;
        handle_ = INVALID_SOCKET;
        return tmp;
    }

    void reset(SOCKET handle = INVALID_SOCKET) {
        close();
        handle_ = handle;
    }

    void close() {
        if (valid()) {
            closesocket(handle_);
            handle_ = INVALID_SOCKET;
        }
    }

private:
    SOCKET handle_{INVALID_SOCKET};
};

}  // namespace network
