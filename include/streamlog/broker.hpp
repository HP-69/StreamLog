#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <thread>
#include <vector>

#include "streamlog/error.hpp"
#include "streamlog/file.hpp"
#include "streamlog/offset_store.hpp"
#include "streamlog/partition.hpp"

namespace streamlog {

struct BrokerConfig {
    std::filesystem::path data_dir = "./data";
    std::uint64_t max_segment_bytes = 10 * 1024 * 1024;
    // Upper bound on how much recent data a power failure can lose.
    std::chrono::milliseconds flush_interval{1000};
};

// Owns all topics. This is the whole broker without the networking, so it can
// be tested directly. All methods are thread-safe and throw BrokerError for
// mistakes made by the caller.
class Broker {
public:
    // Loads every topic found in the data directory.
    explicit Broker(BrokerConfig config);
    // Stops the background flusher and writes everything to disk.
    ~Broker();

    Broker(const Broker&) = delete;
    Broker& operator=(const Broker&) = delete;

    void create_topic(const std::string& topic, std::uint32_t partitions);
    std::uint64_t produce(const std::string& topic, std::uint32_t partition, std::string payload);
    FetchResult fetch(const std::string& topic, std::uint32_t partition, std::uint64_t offset,
                      std::uint32_t max_records) const;

    void commit_offset(const OffsetKey& key, std::uint64_t offset);
    std::optional<std::uint64_t> committed_offset(const OffsetKey& key) const;

private:
    using Topic = std::vector<std::unique_ptr<Partition>>;

    void load_topics();
    void rewind_lost_offsets();
    Topic open_topic(const std::string& name, std::uint32_t partitions) const;
    void flush_loop();
    void flush_all();
    Partition& find_partition(const std::string& topic, std::uint32_t partition) const;

    const BrokerConfig config_;
    File lock_file_;
    OffsetStore offsets_;

    // Guards the map only. Topics are never removed, so a Partition reference
    // stays valid after the lock is released.
    mutable std::shared_mutex topics_mutex_;
    std::map<std::string, Topic> topics_;

    std::mutex stop_mutex_;
    std::condition_variable stop_signal_;
    bool stopping_ = false;
    std::thread flusher_;
};

}  // namespace streamlog
