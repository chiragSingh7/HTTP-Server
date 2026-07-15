#pragma once

#include "protocol/media_payload.hpp"
#include "protocol/packet_types.hpp"

#include <cstdint>
#include <string>

namespace media {

struct StreamSession {
    std::uint64_t stream_id{0};
    std::uint64_t client_id{0};
    protocol::MediaType media_type{protocol::MediaType::Audio};
    std::uint32_t timescale{0};
    std::string meta;

    std::uint32_t next_sequence{0};
    std::uint64_t bytes_relayed{0};
    std::uint32_t chunks_relayed{0};
};

}  // namespace media
