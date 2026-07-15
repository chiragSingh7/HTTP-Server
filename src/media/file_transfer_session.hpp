#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace media {

struct FileTransferSession {
    std::uint64_t transfer_id{0};
    std::uint64_t client_id{0};
    std::uint64_t file_size{0};
    std::uint32_t chunk_size{0};
    std::string filename;

    std::uint32_t expected_chunk_count{0};
    std::vector<bool> chunk_received;
    std::uint64_t bytes_received{0};

    std::uint32_t end_request_count{0};
    std::optional<std::uint32_t> expected_crc32{};
};

}  // namespace media
