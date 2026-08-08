#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "streamlog/file.hpp"

namespace streamlog {

// On-disk layout (big-endian):
//   [8B offset][4B length][8B timestamp_ms][4B checksum][N bytes payload]
// The checksum covers every other field, so damage to the header is caught too.
struct Record {
    std::uint64_t offset = 0;
    std::uint64_t timestamp_ms = 0;
    std::string payload;
};

inline constexpr std::size_t kRecordHeaderSize = 8 + 4 + 8 + 4;
inline constexpr std::size_t kMaxPayloadSize = 1024 * 1024;

inline std::size_t record_size(const Record& record) {
    return kRecordHeaderSize + record.payload.size();
}

std::string encode_record(const Record& record);

// Walks through the records of a log file in order. It reads the file in large
// chunks so that scanning small records does not cost one system call each.
class RecordReader {
public:
    // Reads the byte range [position, end) of the file.
    RecordReader(const File& file, std::uint64_t position, std::uint64_t end)
        : file_(&file), position_(position), end_(end), buffer_start_(position) {}

    // Returns nullopt at the end of the range or at the first invalid record.
    // position() == end tells the two cases apart.
    std::optional<Record> next();

    // File position just after the last valid record.
    std::uint64_t position() const { return position_; }

private:
    // Makes sure `size` bytes starting at position_ are in the buffer.
    bool buffer_has(std::size_t size);

    const File* file_;
    std::uint64_t position_;
    std::uint64_t end_;
    std::string buffer_;
    std::uint64_t buffer_start_;
};

}  // namespace streamlog
