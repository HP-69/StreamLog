#include "streamlog/record.hpp"

#include <algorithm>

#include "streamlog/bytes.hpp"
#include "streamlog/crc32.hpp"
#include "streamlog/file.hpp"

namespace streamlog {
namespace {

constexpr std::size_t kReadChunkSize = 64 * 1024;

std::uint32_t record_checksum(std::uint64_t offset, std::uint64_t timestamp_ms,
                              std::string_view payload) {
    ByteWriter header;
    header.put(offset);
    header.put(static_cast<std::uint32_t>(payload.size()));
    header.put(timestamp_ms);
    // Mixing the two CRCs avoids copying the payload next to the header.
    return crc32(header.data()) ^ crc32(payload);
}

}  // namespace

std::string encode_record(const Record& record) {
    ByteWriter writer;
    writer.reserve(record_size(record));
    writer.put(record.offset);
    writer.put(static_cast<std::uint32_t>(record.payload.size()));
    writer.put(record.timestamp_ms);
    writer.put(record_checksum(record.offset, record.timestamp_ms, record.payload));
    writer.put_raw(record.payload);
    return writer.take();
}

std::optional<Record> RecordReader::next() {
    if (!buffer_has(kRecordHeaderSize)) return std::nullopt;

    ByteReader header(std::string_view(buffer_).substr(position_ - buffer_start_));
    Record record;
    record.offset = header.get<std::uint64_t>();
    const auto length = header.get<std::uint32_t>();
    record.timestamp_ms = header.get<std::uint64_t>();
    const auto checksum = header.get<std::uint32_t>();

    // Check the length first: a corrupt one must not cause a huge read.
    if (length > kMaxPayloadSize) return std::nullopt;
    if (!buffer_has(kRecordHeaderSize + length)) return std::nullopt;

    record.payload =
        buffer_.substr(position_ - buffer_start_ + kRecordHeaderSize, length);
    if (checksum != record_checksum(record.offset, record.timestamp_ms, record.payload)) {
        return std::nullopt;
    }

    position_ += kRecordHeaderSize + length;
    return record;
}

bool RecordReader::buffer_has(std::size_t size) {
    if (size > end_ - position_) return false;
    if (position_ + size <= buffer_start_ + buffer_.size()) return true;

    const std::size_t chunk = static_cast<std::size_t>(
        std::min<std::uint64_t>(end_ - position_, std::max(size, kReadChunkSize)));
    buffer_ = read_at(fd_, chunk, position_);
    buffer_start_ = position_;
    return buffer_.size() >= size;
}

}  // namespace streamlog
