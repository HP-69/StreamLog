#include "streamlog/file.hpp"

#include <cerrno>
#include <fcntl.h>
#include <system_error>
#include <unistd.h>

namespace streamlog {

void throw_errno(const std::string& what) {
    throw std::system_error(errno, std::generic_category(), what);
}

void UniqueFd::reset() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

UniqueFd open_file(const std::filesystem::path& path, int flags) {
    int fd;
    do {
        fd = ::open(path.c_str(), flags | O_CLOEXEC, 0644);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) throw_errno("open " + path.string());
    return UniqueFd(fd);
}

void write_at(int fd, std::string_view data, std::uint64_t position) {
    while (!data.empty()) {
        const ssize_t written =
            ::pwrite(fd, data.data(), data.size(), static_cast<off_t>(position));
        if (written < 0) {
            if (errno == EINTR) continue;
            throw_errno("pwrite");
        }
        data.remove_prefix(static_cast<std::size_t>(written));
        position += static_cast<std::uint64_t>(written);
    }
}

std::string read_at(int fd, std::size_t size, std::uint64_t position) {
    std::string buffer(size, '\0');
    std::size_t total = 0;
    while (total < size) {
        const ssize_t count = ::pread(fd, buffer.data() + total, size - total,
                                      static_cast<off_t>(position + total));
        if (count < 0) {
            if (errno == EINTR) continue;
            throw_errno("pread");
        }
        if (count == 0) break;  // end of file
        total += static_cast<std::size_t>(count);
    }
    buffer.resize(total);
    return buffer;
}

void sync_file(int fd) {
    while (::fsync(fd) < 0) {
        if (errno != EINTR) throw_errno("fsync");
    }
}

void sync_directory(const std::filesystem::path& dir) {
    sync_file(open_file(dir, O_RDONLY | O_DIRECTORY).get());
}

void write_file_atomically(const std::filesystem::path& path, std::string_view data) {
    std::filesystem::path temp = path;
    temp += ".tmp";

    UniqueFd fd = open_file(temp, O_WRONLY | O_CREAT | O_TRUNC);
    write_at(fd.get(), data, 0);
    sync_file(fd.get());  // the data must be on disk before the rename is

    std::filesystem::rename(temp, path);
    sync_directory(path.parent_path());
}

}  // namespace streamlog
