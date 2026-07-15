#include "protocol/frame_reader.hpp"

#include <algorithm>
#include <cstring>
#include <span>

namespace protocol {

FrameReader::FrameReader(const std::size_t max_payload_size)
    : max_payload_size_(max_payload_size) {
    pending_.reserve(4096);
}

void FrameReader::append(const char* data, const std::size_t size) {
    if (data == nullptr || size == 0) {
        return;
    }

    pending_.insert(pending_.end(), data, data + size);

    const std::size_t max_pending = kHeaderSize + max_payload_size_ + 64;
    if (pending_.size() > max_pending) {
        pending_.erase(pending_.begin(),
                       pending_.begin() + static_cast<std::ptrdiff_t>(pending_.size() - max_pending));
    }
}

std::optional<Packet> FrameReader::try_pop_packet() {
    while (true) {
        if (pending_.size() < kHeaderSize) {
            return std::nullopt;
        }

        std::size_t sync_offset = 0;
        if (!find_sync_offset(sync_offset)) {
            pending_.clear();
            return std::nullopt;
        }

        if (sync_offset > 0) {
            discard(sync_offset);
            if (pending_.size() < kHeaderSize) {
                return std::nullopt;
            }
        }

        const auto buffer = std::span<const std::uint8_t>(pending_.data(), pending_.size());
        const SerializeError err = Serializer::validate_frame(buffer, max_payload_size_);

        if (err == SerializeError::BufferTooSmall) {
            return std::nullopt;
        }

        if (err != SerializeError::None) {
            discard(1);
            continue;
        }

        PacketHeader header{};
        std::memcpy(&header, pending_.data(), kHeaderSize);
        const std::size_t frame_size = kHeaderSize + header.payload_size;

        auto packet = Serializer::deserialize(
            std::span<const std::uint8_t>(pending_.data(), frame_size));
        discard(frame_size);

        if (!packet.has_value()) {
            continue;
        }

        return packet;
    }
}

bool FrameReader::find_sync_offset(std::size_t& out_offset) const {
    if (pending_.size() < sizeof(std::uint32_t)) {
        return false;
    }

    const auto magic_bytes = reinterpret_cast<const std::uint8_t*>(&kMagic);
    const std::size_t limit = pending_.size() - sizeof(std::uint32_t);

    for (std::size_t i = 0; i <= limit; ++i) {
        if (std::memcmp(pending_.data() + i, magic_bytes, sizeof(std::uint32_t)) == 0) {
            out_offset = i;
            return true;
        }
    }

    return false;
}

void FrameReader::discard(const std::size_t count) {
    if (count >= pending_.size()) {
        pending_.clear();
        return;
    }

    pending_.erase(pending_.begin(),
                   pending_.begin() + static_cast<std::ptrdiff_t>(count));
}

void FrameReader::clear() {
    pending_.clear();
}

}  // namespace protocol
