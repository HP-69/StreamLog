#ifndef _WIN32

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

#include "streamlog/file.hpp"

namespace streamlog {
namespace {

[[noreturn]] void throw_last_error(const std::string& what) {
    throw std::system_error(errno, std::generic_category(), what);
}

int open_or_throw(const std::filesystem::path& path, int flags) {
    int fd;
    do {
        fd = ::open(path.c_str(), flags | O_CLOEXEC, 0644);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) throw_last_error("open " + path.string());
    return fd;
}

int to_flags(File::Mode mode) {
    switch (mode) {
        case File::Mode::Read: return O_RDONLY;
        case File::Mode::ReadWrite: return O_RDWR | O_CREAT;
        case File::Mode::Truncate: return O_RDWR | O_CREAT | O_TRUNC;
    }
    throw std::invalid_argument("unknown file mode");
}

}  // namespace

File::File(const std::filesystem::path& path, Mode mode)
    : handle_(open_or_throw(path, to_flags(mode))) {}

std::optional<File> File::open_exclusive(const std::filesystem::path& path) {
    File file(path, Mode::ReadWrite);
    if (::flock(file.handle_, LOCK_EX | LOCK_NB) < 0) {
        if (errno == EWOULDBLOCK) return std::nullopt;
        throw_last_error("flock");
    }
    return file;
}

std::string File::read_at(std::size_t size, std::uint64_t position) const {
    std::string buffer(size, '\0');
    std::size_t total = 0;
    while (total < size) {
        const ssize_t count = ::pread(handle_, buffer.data() + total, size - total,
                                      static_cast<off_t>(position + total));
        if (count < 0) {
            if (errno == EINTR) continue;
            throw_last_error("pread");
        }
        if (count == 0) break;  // end of file
        total += static_cast<std::size_t>(count);
    }
    buffer.resize(total);
    return buffer;
}

void File::write_at(std::string_view data, std::uint64_t position) {
    while (!data.empty()) {
        const ssize_t written =
            ::pwrite(handle_, data.data(), data.size(), static_cast<off_t>(position));
        if (written < 0) {
            if (errno == EINTR) continue;
            throw_last_error("pwrite");
        }
        data.remove_prefix(static_cast<std::size_t>(written));
        position += static_cast<std::uint64_t>(written);
    }
}

void File::truncate(std::uint64_t size) {
    if (::ftruncate(handle_, static_cast<off_t>(size)) < 0) throw_last_error("ftruncate");
}

std::uint64_t File::size() const {
    struct stat info {};
    if (::fstat(handle_, &info) < 0) throw_last_error("fstat");
    return static_cast<std::uint64_t>(info.st_size);
}

void File::sync() const {
    while (::fsync(handle_) < 0) {
        if (errno != EINTR) throw_last_error("fsync");
    }
}

void File::close() {
    if (handle_ != kNoHandle) ::close(handle_);
    handle_ = kNoHandle;
}

void sync_directory(const std::filesystem::path& dir) { File(dir, File::Mode::Read).sync(); }

void raise_open_file_limit() {
    rlimit limit{};
    if (::getrlimit(RLIMIT_NOFILE, &limit) != 0) return;
    limit.rlim_cur = std::min<rlim_t>(limit.rlim_max, 10240);
    ::setrlimit(RLIMIT_NOFILE, &limit);
}

}  // namespace streamlog

#endif
