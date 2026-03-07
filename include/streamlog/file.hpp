#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>

namespace streamlog {

// Owns a file descriptor (file, socket or pipe) and closes it exactly once.
class UniqueFd {
public:
    UniqueFd() = default;
    explicit UniqueFd(int fd) : fd_(fd) {}
    ~UniqueFd() { reset(); }

    UniqueFd(UniqueFd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    UniqueFd& operator=(UniqueFd&& other) noexcept {
        if (this != &other) {
            reset();
            fd_ = std::exchange(other.fd_, -1);
        }
        return *this;
    }

    int get() const { return fd_; }
    bool valid() const { return fd_ >= 0; }
    void reset();

private:
    int fd_ = -1;
};

// Thin wrappers over POSIX file calls. They retry on EINTR, finish short
// reads/writes, and throw std::system_error on failure.

UniqueFd open_file(const std::filesystem::path& path, int flags);
void write_at(int fd, std::string_view data, std::uint64_t position);
// Returns fewer than `size` bytes only when the end of the file is reached.
std::string read_at(int fd, std::size_t size, std::uint64_t position);
void sync_file(int fd);
// A new or renamed file is only durable once its directory is synced too.
void sync_directory(const std::filesystem::path& dir);

// Replaces `path` so that a crash leaves either the old or the new content.
void write_file_atomically(const std::filesystem::path& path, std::string_view data);

[[noreturn]] void throw_errno(const std::string& what);

}  // namespace streamlog
