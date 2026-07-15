#pragma once

#include "protocol/packet.hpp"
#include "protocol/serializer.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace protocol {

class FrameReader {
public:
    explicit FrameReader(std::size_t max_payload_size);

    void append(const char* data, std::size_t size);
    [[nodiscard]] std::optional<Packet> try_pop_packet();
    void clear();

    [[nodiscard]] std::size_t pending_size() const noexcept { return pending_.size(); }

private:
    [[nodiscard]] bool find_sync_offset(std::size_t& out_offset) const;
    void discard(std::size_t count);

    std::size_t max_payload_size_;
    std::vector<std::uint8_t> pending_;
};

}  // namespace protocol
