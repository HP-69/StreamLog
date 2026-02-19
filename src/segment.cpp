#include "streamlog/segment.hpp"

#include <fcntl.h>
#include <format>

namespace streamlog {

Segment::Segment(const std::filesystem::path& dir, std::uint64_t base_offset)
    : fd_(open_file(dir / file_name(base_offset), O_RDWR | O_CREAT)),
      base_offset_(base_offset),
      next_offset_(base_offset) {}

// Zero-padded so that listing the directory shows segments in offset order.
std::filesystem::path Segment::file_name(std::uint64_t base_offset) {
    return std::format("{:020}.log", base_offset);
}

void Segment::append(const Record& record) {
    const std::string bytes = encode_record(record);
    // State changes only after the write succeeds. If the disk fills up halfway
    // through, the next append simply overwrites the partial record.
    write_at(fd_.get(), bytes, size_);
    size_ += bytes.size();
    next_offset_ = record.offset + 1;
}

RecordReader Segment::reader_at(std::uint64_t offset) const {
    RecordReader reader(fd_.get(), 0, size_);
    for (std::uint64_t current = base_offset_; current < offset; ++current) {
        if (!reader.next()) break;
    }
    return reader;
}

}  // namespace streamlog
