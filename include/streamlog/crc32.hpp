#pragma once

#include <cstdint>
#include <string_view>

namespace streamlog {

// CRC-32 (IEEE 802.3), the same checksum used by zlib and Ethernet.
std::uint32_t crc32(std::string_view data);

}  // namespace streamlog
