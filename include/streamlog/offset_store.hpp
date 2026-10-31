#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>

namespace streamlog {

struct OffsetKey {
    std::string group;
    std::string topic;
    std::uint32_t partition = 0;

    auto operator<=>(const OffsetKey&) const = default;
};

// Remembers how far each consumer group has read. Commits only touch memory;
// flush() writes a snapshot of the whole map to disk.
//
// File layout: [4B count] { [str group][str topic][4B partition][8B offset] }... [4B crc]
class OffsetStore {
public:
    // Loads the previous snapshot if there is one.
    explicit OffsetStore(std::filesystem::path file);

    void commit(const OffsetKey& key, std::uint64_t offset);
    std::optional<std::uint64_t> committed(const OffsetKey& key) const;

    // Moves every group that is past `end` of a partition back to `end`. Returns
    // how many were moved.
    std::size_t rewind_past(const std::string& topic, std::uint32_t partition, std::uint64_t end);

    // Does nothing if no offset was committed since the last flush.
    void flush();

private:
    void load();

    const std::filesystem::path file_;

    std::mutex flush_mutex_;  // one flush at a time; taken before mutex_
    mutable std::mutex mutex_;
    std::map<OffsetKey, std::uint64_t> offsets_;
    bool dirty_ = false;
};

}  // namespace streamlog
