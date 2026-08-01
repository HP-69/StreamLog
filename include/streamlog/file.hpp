#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace streamlog {

// An open file that closes itself. The implementation is in file_windows.cpp
// and file_posix.cpp; everything else in the project is plain C++.
//
// Reads and writes take an explicit position instead of using a shared "current
// position". That is what makes parallel reads from several threads safe.
// All methods throw std::system_error on failure.
class File {
public:
    enum class Mode {
        Read,       // the file must exist
        ReadWrite,  // created if it does not exist
        Truncate,   // like ReadWrite, but starts out empty
    };

    File() = default;
    File(const std::filesystem::path& path, Mode mode);
    ~File() { close(); }

    File(File&& other) noexcept : handle_(std::exchange(other.handle_, kNoHandle)) {}
    File& operator=(File&& other) noexcept {
        std::swap(handle_, other.handle_);
        return *this;
    }

    // Opens a file that only one process can hold at a time. Returns nullopt if
    // another one has it. The OS releases it even if the process crashes.
    static std::optional<File> open_exclusive(const std::filesystem::path& path);

    // Returns fewer than `size` bytes only when the end of the file is reached.
    std::string read_at(std::size_t size, std::uint64_t position) const;
    void write_at(std::string_view data, std::uint64_t position);
    void truncate(std::uint64_t size);
    std::uint64_t size() const;

    // Forces written data from the OS cache to the disk.
    void sync() const;

    void close();

private:
#ifdef _WIN32
    using Handle = void*;
    static constexpr Handle kNoHandle = nullptr;
#else
    using Handle = int;
    static constexpr Handle kNoHandle = -1;
#endif
    Handle handle_ = kNoHandle;
};

// Makes new and renamed files in `dir` durable.
void sync_directory(const std::filesystem::path& dir);

// Allows the process to keep many segment files open.
void raise_open_file_limit();

// Replaces `path` so that a crash leaves either the old or the new content.
void write_file_atomically(const std::filesystem::path& path, std::string_view data);

}  // namespace streamlog
