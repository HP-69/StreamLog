#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include "streamlog/file.hpp"
#include "streamlog/record.hpp"

namespace streamlog {

// One append-only file, named after the offset of its first record.
// Segment does no locking of its own; Partition is responsible for that.
class Segment {
public:
    // Opens `<base_offset>.log` in `dir`, creating it if it does not exist.
    // Call recover() before using a file that already has data.
    Segment(const std::filesystem::path& dir, std::uint64_t base_offset);

    // Scans the file, verifies every record and rebuilds the index. Stops at
    // the first invalid record and returns how many bytes were left unread.
    std::uint64_t recover();

    // Cuts off everything after the last valid record.
    void truncate_tail();

    void append(const Record& record);

    // Returns a reader whose next record is the one at `offset`.
    RecordReader reader_at(std::uint64_t offset) const;

    void sync() const { sync_file(fd_.get()); }

    std::uint64_t base_offset() const { return base_offset_; }
    std::uint64_t next_offset() const { return next_offset_; }
    std::uint64_t size() const { return size_; }

    static std::filesystem::path file_name(std::uint64_t base_offset);

private:
    // The index is sparse: it has one entry for every kIndexInterval records.
    // A lookup finds the closest entry before the target and scans from there.
    struct IndexEntry {
        std::uint64_t offset;
        std::uint64_t position;
    };
    static constexpr std::uint64_t kIndexInterval = 100;

    void track_record(std::uint64_t offset, std::uint64_t bytes);

    UniqueFd fd_;
    std::uint64_t base_offset_;
    std::uint64_t next_offset_;
    std::uint64_t size_ = 0;
    std::vector<IndexEntry> index_;
};

}  // namespace streamlog
