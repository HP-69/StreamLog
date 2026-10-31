#include "streamlog/offset_store.hpp"

#include <stdexcept>

#include "streamlog/bytes.hpp"
#include "streamlog/crc32.hpp"
#include "streamlog/file.hpp"

namespace streamlog {

OffsetStore::OffsetStore(std::filesystem::path file) : file_(std::move(file)) {
    if (std::filesystem::exists(file_)) load();
}

void OffsetStore::commit(const OffsetKey& key, std::uint64_t offset) {
    std::lock_guard lock(mutex_);
    offsets_[key] = offset;
    dirty_ = true;
}

std::optional<std::uint64_t> OffsetStore::committed(const OffsetKey& key) const {
    std::lock_guard lock(mutex_);
    const auto it = offsets_.find(key);
    if (it == offsets_.end()) return std::nullopt;
    return it->second;
}

std::size_t OffsetStore::rewind_past(const std::string& topic, std::uint32_t partition,
                                     std::uint64_t end) {
    std::lock_guard lock(mutex_);
    std::size_t moved = 0;
    for (auto& [key, offset] : offsets_) {
        if (key.topic != topic || key.partition != partition || offset <= end) continue;
        offset = end;
        dirty_ = true;
        ++moved;
    }
    return moved;
}

void OffsetStore::flush() {
    std::lock_guard flush_lock(flush_mutex_);

    // Copy under the lock, write without it: commits never wait for the disk.
    std::map<OffsetKey, std::uint64_t> snapshot;
    {
        std::lock_guard lock(mutex_);
        if (!dirty_) return;
        snapshot = offsets_;
        dirty_ = false;
    }

    ByteWriter writer;
    writer.put(static_cast<std::uint32_t>(snapshot.size()));
    for (const auto& [key, offset] : snapshot) {
        writer.put_string(key.group);
        writer.put_string(key.topic);
        writer.put(key.partition);
        writer.put(offset);
    }
    writer.put(crc32(writer.data()));

    try {
        write_file_atomically(file_, writer.data());
    } catch (...) {
        std::lock_guard lock(mutex_);
        dirty_ = true;  // try again on the next flush
        throw;
    }
}

void OffsetStore::load() {
    const std::string data =
        File(file_, File::Mode::Read).read_at(std::filesystem::file_size(file_), 0);

    // The last four bytes are the checksum of everything before them.
    const std::string_view view(data);
    if (view.size() < sizeof(std::uint32_t)) throw std::runtime_error("corrupt " + file_.string());
    const std::string_view body = view.substr(0, view.size() - sizeof(std::uint32_t));
    if (ByteReader(view.substr(body.size())).get<std::uint32_t>() != crc32(body)) {
        throw std::runtime_error("corrupt " + file_.string());
    }

    ByteReader reader(body);
    const auto count = reader.get<std::uint32_t>();
    for (std::uint32_t i = 0; i < count; ++i) {
        OffsetKey key;
        key.group = reader.get_string();
        key.topic = reader.get_string();
        key.partition = reader.get<std::uint32_t>();
        offsets_[key] = reader.get<std::uint64_t>();
    }
}

}  // namespace streamlog
