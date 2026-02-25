#include "streamlog/segment.hpp"

#include <algorithm>
#include <fcntl.h>
#include <format>
#include <iterator>
#include <unistd.h>

namespace streamlog {

Segment::Segment(const std::filesystem::path& dir, std::uint64_t base_offset)
    : fd_(open_file(dir / file_name(base_offset), O_RDWR | O_CREAT)),
      base_offset_(base_offset),
      next_offset_(base_offset) {}

// Zero-padded so that listing the directory shows segments in offset order.
std::filesystem::path Segment::file_name(std::uint64_t base_offset) {
    return std::format("{:020}.log", base_offset);
}

std::uint64_t Segment::recover() {
    const off_t end = ::lseek(fd_.get(), 0, SEEK_END);
    if (end < 0) throw_errno("lseek");
    const auto file_size = static_cast<std::uint64_t>(end);

    index_.clear();
    size_ = 0;
    next_offset_ = base_offset_;

    RecordReader reader(fd_.get(), 0, file_size);
    while (auto record = reader.next()) {
        if (record->offset != next_offset_) break;  // offsets must have no gaps
        track_record(record->offset, record_size(*record));
    }
    return file_size - size_;
}

void Segment::truncate_tail() {
    if (::ftruncate(fd_.get(), static_cast<off_t>(size_)) < 0) throw_errno("ftruncate");
    sync();
}

void Segment::append(const Record& record) {
    const std::string bytes = encode_record(record);
    // State changes only after the write succeeds. If the disk fills up halfway
    // through, the next append simply overwrites the partial record.
    write_at(fd_.get(), bytes, size_);
    track_record(record.offset, bytes.size());
}

void Segment::track_record(std::uint64_t offset, std::uint64_t bytes) {
    if ((offset - base_offset_) % kIndexInterval == 0) {
        index_.push_back({offset, size_});
    }
    size_ += bytes;
    next_offset_ = offset + 1;
}

RecordReader Segment::reader_at(std::uint64_t offset) const {
    // Binary search for the last index entry at or before `offset`.
    auto after = std::ranges::upper_bound(index_, offset, {}, &IndexEntry::offset);
    IndexEntry start{base_offset_, 0};
    if (after != index_.begin()) start = *std::prev(after);

    RecordReader reader(fd_.get(), start.position, size_);
    for (std::uint64_t current = start.offset; current < offset; ++current) {
        if (!reader.next()) break;
    }
    return reader;
}

}  // namespace streamlog
