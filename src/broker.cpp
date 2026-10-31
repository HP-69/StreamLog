#include "streamlog/broker.hpp"

#include <algorithm>
#include <mutex>
#include <stdexcept>

#include "streamlog/log.hpp"

namespace streamlog {
namespace {

namespace fs = std::filesystem;

constexpr std::uint32_t kMaxPartitions = 256;
constexpr std::size_t kMaxFetchBytes = 1024 * 1024;
constexpr const char* kOffsetsFile = "offsets.dat";

// Topic names become directory names, so this also blocks paths like "../x".
// Names starting with '.' are reserved for the broker's own files, and Windows
// silently drops a '.' at the end of a directory name.
void check_topic_name(const std::string& name) {
    const bool valid_chars = std::ranges::all_of(name, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '.' || c == '_' || c == '-';
    });
    if (name.empty() || name.size() > 200 || name.front() == '.' || name.back() == '.' || !valid_chars ||
        name.starts_with(kOffsetsFile)) {
        throw BrokerError(Status::BadRequest, "invalid topic name");
    }
}

// Two brokers appending to the same files would corrupt them. The kernel
// releases the lock when the process ends, even after a crash.
File lock_data_dir(const fs::path& dir) {
    fs::create_directories(dir);
    std::optional<File> lock = File::open_exclusive(dir / ".lock");
    if (!lock) throw std::runtime_error(dir.string() + " is in use by another broker");
    return std::move(*lock);
}

}  // namespace

Broker::Broker(BrokerConfig config)
    : config_(std::move(config)),
      lock_file_(lock_data_dir(config_.data_dir)),
      offsets_(config_.data_dir / kOffsetsFile) {
    load_topics();
    rewind_lost_offsets();
    flusher_ = std::thread([this] { flush_loop(); });
}

Broker::~Broker() {
    {
        std::lock_guard lock(stop_mutex_);
        stopping_ = true;
    }
    stop_signal_.notify_one();
    flusher_.join();
}

void Broker::flush_loop() {
    std::unique_lock lock(stop_mutex_);
    bool last_round = false;
    while (!last_round) {
        // Wakes up after the interval, or right away when stopping.
        last_round = stop_signal_.wait_for(lock, config_.flush_interval, [&] { return stopping_; });
        flush_all();
    }
}

void Broker::flush_all() {
    // Collect first: holding topics_mutex_ during an fsync could stall clients.
    std::vector<Partition*> partitions;
    {
        std::shared_lock lock(topics_mutex_);
        for (const auto& [name, topic] : topics_) {
            for (const auto& partition : topic) partitions.push_back(partition.get());
        }
    }

    // One failure must not stop the others. Whatever failed stays marked as
    // dirty and is tried again in the next round.
    auto attempt = [](auto flush) {
        try {
            flush();
        } catch (const std::exception& error) {
            log(LogLevel::Error, std::string("flush failed: ") + error.what());
        }
    };
    for (Partition* partition : partitions) attempt([&] { partition->sync(); });
    attempt([&] { offsets_.flush(); });
}

void Broker::load_topics() {
    for (const auto& entry : fs::directory_iterator(config_.data_dir)) {
        const std::string name = entry.path().filename().string();
        if (!entry.is_directory() || name.starts_with('.')) continue;

        std::uint32_t partitions = 0;
        while (fs::is_directory(entry.path() / std::to_string(partitions))) ++partitions;
        if (partitions > 0) topics_[name] = open_topic(name, partitions);
    }
}

// A power failure can lose the newest records but keep a commit that covers
// them. Left alone, that group would skip the records that reuse those offsets.
void Broker::rewind_lost_offsets() {
    for (const auto& [name, topic] : topics_) {
        for (std::uint32_t i = 0; i < topic.size(); ++i) {
            const std::uint64_t end = topic[i]->end_offset();
            if (const std::size_t groups = offsets_.rewind_past(name, i, end); groups > 0) {
                log(LogLevel::Warn, "recovery: moved " + std::to_string(groups) +
                                        " consumer group(s) back to the end of " + name + "/" +
                                        std::to_string(i) + " at offset " + std::to_string(end));
            }
        }
    }
}

Broker::Topic Broker::open_topic(const std::string& name, std::uint32_t partitions) const {
    Topic topic;
    for (std::uint32_t i = 0; i < partitions; ++i) {
        topic.push_back(std::make_unique<Partition>(config_.data_dir / name / std::to_string(i),
                                                    config_.max_segment_bytes));
    }
    return topic;
}

void Broker::create_topic(const std::string& name, std::uint32_t partitions) {
    check_topic_name(name);
    if (partitions == 0 || partitions > kMaxPartitions) {
        throw BrokerError(Status::BadRequest, "partition count must be between 1 and " +
                                                  std::to_string(kMaxPartitions));
    }

    std::unique_lock lock(topics_mutex_);
    // Asking the file system also catches "Orders" vs "orders" on
    // case-insensitive disks, where both would share one directory.
    const fs::path dir = config_.data_dir / name;
    if (topics_.contains(name) || fs::exists(dir)) {
        throw BrokerError(Status::TopicExists, "topic already exists: " + name);
    }

    // Build the directories under a hidden name, then rename. A crash can never
    // leave a topic behind with only some of its partitions.
    const fs::path staging = config_.data_dir / ".new-topic";
    fs::remove_all(staging);
    for (std::uint32_t i = 0; i < partitions; ++i) {
        fs::create_directories(staging / std::to_string(i));
    }
    sync_directory(staging);
    fs::rename(staging, dir);
    sync_directory(config_.data_dir);

    topics_[name] = open_topic(name, partitions);
}

std::uint64_t Broker::produce(const std::string& topic, std::uint32_t partition,
                              std::string payload) {
    if (payload.size() > kMaxPayloadSize) {
        throw BrokerError(Status::BadRequest, "payload is larger than 1 MiB");
    }
    return find_partition(topic, partition).append(std::move(payload));
}

FetchResult Broker::fetch(const std::string& topic, std::uint32_t partition, std::uint64_t offset,
                          std::uint32_t max_records) const {
    const Partition& log = find_partition(topic, partition);
    try {
        return log.fetch(offset, max_records, kMaxFetchBytes);
    } catch (const std::out_of_range& error) {
        throw BrokerError(Status::OffsetOutOfRange, error.what());
    }
}

void Broker::commit_offset(const OffsetKey& key, std::uint64_t offset) {
    if (key.group.empty()) throw BrokerError(Status::BadRequest, "group must not be empty");
    if (offset > find_partition(key.topic, key.partition).end_offset()) {
        throw BrokerError(Status::OffsetOutOfRange, "cannot commit past the end of the log");
    }
    offsets_.commit(key, offset);
}

std::optional<std::uint64_t> Broker::committed_offset(const OffsetKey& key) const {
    find_partition(key.topic, key.partition);  // reports unknown topics
    return offsets_.committed(key);
}

Partition& Broker::find_partition(const std::string& topic, std::uint32_t partition) const {
    std::shared_lock lock(topics_mutex_);
    const auto it = topics_.find(topic);
    if (it == topics_.end()) throw BrokerError(Status::UnknownTopic, "unknown topic: " + topic);
    if (partition >= it->second.size()) {
        throw BrokerError(Status::UnknownTopic, "topic " + topic + " has no partition " +
                                                    std::to_string(partition));
    }
    return *it->second[partition];
}

}  // namespace streamlog
