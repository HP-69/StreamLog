#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <vector>

#include "streamlog/segment.hpp"

namespace streamlog {

struct FetchResult {
    std::vector<Record> records;
    std::uint64_t end_offset = 0;  // offset the next appended record will get
};

// An ordered log of records, split into segment files. Only the last segment
// (the active one) is ever written to.
//
// Thread safety: append() takes the mutex exclusively, fetch() takes it shared.
// Readers can run in parallel because pread() does not use the shared file
// position.
class Partition {
public:
    // Opens the partition stored in `dir`, or creates an empty one. A record
    // that was cut short by a crash is removed from the end of the log.
    Partition(std::filesystem::path dir, std::uint64_t max_segment_bytes);

    // Returns the offset given to the record.
    std::uint64_t append(std::string payload);

    // Reads records starting at `offset`. Always returns at least one record if
    // there is one, even if it is larger than `max_bytes`.
    // Throws std::out_of_range if `offset` is past the end of the log.
    FetchResult fetch(std::uint64_t offset, std::size_t max_records,
                      std::size_t max_bytes) const;

    // Forces appended records from the OS page cache to disk.
    void sync();

    std::uint64_t end_offset() const;
    std::size_t segment_count() const;

private:
    std::shared_lock<std::shared_mutex> lock_for_reading() const;
    void load_segments();
    void roll_segment();
    void add_segment(std::uint64_t base_offset);
    const Segment& segment_for(std::uint64_t offset) const;

    const std::filesystem::path dir_;
    const std::uint64_t max_segment_bytes_;

    std::atomic<bool> dirty_ = false;  // appended to since the last sync

    // std::shared_mutex makes no fairness promise. On Linux, a steady stream of
    // readers can keep a writer waiting forever. So everyone passes through the
    // turnstile first: a waiting writer holds it, and new readers queue behind.
    mutable std::mutex turnstile_;
    mutable std::shared_mutex mutex_;
    std::vector<std::unique_ptr<Segment>> segments_;  // sorted by base offset
};

}  // namespace streamlog
