#include "streamlog/partition.hpp"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <stdexcept>

#include "streamlog/log.hpp"

namespace streamlog {
namespace {

std::uint64_t now_ms() {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

}  // namespace

Partition::Partition(std::filesystem::path dir, std::uint64_t max_segment_bytes)
    : dir_(std::move(dir)), max_segment_bytes_(max_segment_bytes) {
    std::filesystem::create_directories(dir_);
    load_segments();
    if (segments_.empty()) add_segment(0);
}

void Partition::load_segments() {
    std::vector<std::uint64_t> base_offsets;
    for (const auto& entry : std::filesystem::directory_iterator(dir_)) {
        if (entry.path().extension() == ".log") {
            base_offsets.push_back(std::stoull(entry.path().stem().string()));
        }
    }
    std::ranges::sort(base_offsets);

    for (std::uint64_t base_offset : base_offsets) {
        const std::uint64_t expected = segments_.empty() ? 0 : segments_.back()->next_offset();
        if (base_offset != expected) {
            throw std::runtime_error("missing records before offset " +
                                     std::to_string(base_offset) + " in " + dir_.string());
        }

        auto segment = std::make_unique<Segment>(dir_, base_offset);
        const std::uint64_t invalid_bytes = segment->recover();
        if (invalid_bytes > 0) {
            // Older segments were synced when they were closed, so damage there
            // is not a torn write. Refuse to start instead of dropping data.
            if (base_offset != base_offsets.back()) {
                throw std::runtime_error("corrupt segment " + std::to_string(base_offset) +
                                         " in " + dir_.string());
            }
            log(LogLevel::Warn, "recovery: removed " + std::to_string(invalid_bytes) +
                                    " invalid bytes from the end of " + dir_.string());
            segment->truncate_tail();
        }
        segments_.push_back(std::move(segment));
    }
}

void Partition::add_segment(std::uint64_t base_offset) {
    segments_.push_back(std::make_unique<Segment>(dir_, base_offset));
    sync_directory(dir_);
}

std::uint64_t Partition::append(std::string payload) {
    if (payload.size() > kMaxPayloadSize) throw std::length_error("payload too large");

    std::lock_guard turn(turnstile_);
    std::unique_lock lock(mutex_);
    const Record record{segments_.back()->next_offset(), now_ms(), std::move(payload)};

    const std::uint64_t active_size = segments_.back()->size();
    if (active_size > 0 && active_size + record_size(record) > max_segment_bytes_) {
        roll_segment();
    }
    segments_.back()->append(record);
    dirty_ = true;
    return record.offset;
}

std::shared_lock<std::shared_mutex> Partition::lock_for_reading() const {
    std::lock_guard turn(turnstile_);  // released as soon as the read lock is held
    return std::shared_lock(mutex_);
}

void Partition::roll_segment() {
    // The old segment is complete, so make it durable before moving on. This is
    // why recovery only ever has to repair the active segment.
    segments_.back()->truncate_tail();
    add_segment(segments_.back()->next_offset());
}

FetchResult Partition::fetch(std::uint64_t offset, std::size_t max_records,
                             std::size_t max_bytes) const {
    const auto lock = lock_for_reading();
    FetchResult result;
    result.end_offset = segments_.back()->next_offset();
    if (offset > result.end_offset) throw std::out_of_range("offset is past the end of the log");

    std::size_t bytes = 0;
    while (offset < result.end_offset && result.records.size() < max_records) {
        const Segment& segment = segment_for(offset);
        RecordReader reader = segment.reader_at(offset);

        while (offset < segment.next_offset() && result.records.size() < max_records) {
            auto record = reader.next();
            if (!record) throw std::runtime_error("corrupt record in " + dir_.string());

            bytes += record_size(*record);
            if (bytes > max_bytes && !result.records.empty()) return result;
            result.records.push_back(std::move(*record));
            ++offset;
        }
    }
    return result;
}

void Partition::sync() {
    // A shared lock is enough: it keeps the active segment from changing while
    // still letting consumers read during the slow fsync.
    const auto lock = lock_for_reading();
    if (!dirty_.exchange(false)) return;
    try {
        segments_.back()->sync();
    } catch (...) {
        dirty_ = true;
        throw;
    }
}

const Segment& Partition::segment_for(std::uint64_t offset) const {
    auto after = std::ranges::upper_bound(segments_, offset, {},
                                          [](const auto& s) { return s->base_offset(); });
    return **std::prev(after);
}

std::uint64_t Partition::end_offset() const {
    const auto lock = lock_for_reading();
    return segments_.back()->next_offset();
}

std::size_t Partition::segment_count() const {
    const auto lock = lock_for_reading();
    return segments_.size();
}

}  // namespace streamlog
