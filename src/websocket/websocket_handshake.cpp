#include "websocket/websocket_handshake.hpp"

#include "websocket/base64.hpp"
#include "websocket/websocket_types.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <wincrypt.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <string>

namespace websocket {

namespace {

std::string to_lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

bool contains_token(std::string_view haystack, std::string_view token) {
    std::string lowered(haystack);
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });

    std::string needle(token);
    std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });

    return lowered.find(needle) != std::string::npos;
}

std::array<std::uint8_t, 20> sha1(std::string_view input) {
    HCRYPTPROV provider = 0;
    HCRYPTHASH hash = 0;

    if (!CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        throw std::runtime_error("CryptAcquireContext failed");
    }

    if (!CryptCreateHash(provider, CALG_SHA1, 0, 0, &hash)) {
        CryptReleaseContext(provider, 0);
        throw std::runtime_error("CryptCreateHash failed");
    }

    if (!CryptHashData(hash,
                       reinterpret_cast<const BYTE*>(input.data()),
                       static_cast<DWORD>(input.size()),
                       0)) {
        CryptDestroyHash(hash);
        CryptReleaseContext(provider, 0);
        throw std::runtime_error("CryptHashData failed");
    }

    DWORD hash_len = static_cast<DWORD>(sizeof(std::array<std::uint8_t, 20>));
    std::array<std::uint8_t, 20> digest{};
    if (!CryptGetHashParam(hash, HP_HASHVAL, digest.data(), &hash_len, 0)) {
        CryptDestroyHash(hash);
        CryptReleaseContext(provider, 0);
        throw std::runtime_error("CryptGetHashParam failed");
    }

    CryptDestroyHash(hash);
    CryptReleaseContext(provider, 0);
    return digest;
}

}  // namespace

std::optional<HandshakeRequest> parse_upgrade_request(const http::HttpRequest& request) {
    if (request.method != http::HttpMethod::Get) {
        return std::nullopt;
    }

    if (!contains_token(request.header("connection"), "upgrade")) {
        return std::nullopt;
    }

    const std::string_view upgrade = request.header("upgrade");
    if (to_lower(std::string(upgrade)) != "websocket") {
        return std::nullopt;
    }

    const std::string_view version = request.header("sec-websocket-version");
    if (version != "13") {
        return std::nullopt;
    }

    const std::string_view sec_key = request.header("sec-websocket-key");
    if (sec_key.empty()) {
        return std::nullopt;
    }

    return HandshakeRequest{std::string(sec_key)};
}

std::string compute_accept_key(const std::string_view sec_websocket_key) {
    const std::string combined = std::string(sec_websocket_key) + std::string(kGuid);
    const auto digest = sha1(combined);
    return base64_encode(digest);
}

http::HttpResponse make_upgrade_response(const std::string_view sec_websocket_key) {
    return http::HttpResponse{}
        .status(http::HttpStatus::SwitchingProtocols)
        .header("Upgrade", "websocket")
        .header("Connection", "Upgrade")
        .header("Sec-WebSocket-Accept", compute_accept_key(sec_websocket_key))
        .header("Sec-WebSocket-Version", "13");
}

}  // namespace websocket
