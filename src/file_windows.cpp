#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <system_error>

#include "streamlog/file.hpp"

namespace streamlog {
namespace {

constexpr DWORD kShareWithAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

[[noreturn]] void throw_last_error(const std::string& what) {
    throw std::system_error(static_cast<int>(::GetLastError()), std::system_category(), what);
}

// OVERLAPPED carries the position of a read or write, like pread() on POSIX.
OVERLAPPED at_position(std::uint64_t position) {
    OVERLAPPED where{};
    where.Offset = static_cast<DWORD>(position & 0xFFFFFFFF);
    where.OffsetHigh = static_cast<DWORD>(position >> 32);
    return where;
}

// One call transfers at most a DWORD worth of bytes, so large ones are split.
DWORD chunk_size(std::size_t remaining) {
    return static_cast<DWORD>(std::min<std::size_t>(remaining, 1u << 30));
}

}  // namespace

File::File(const std::filesystem::path& path, Mode mode) {
    const DWORD access = mode == Mode::Read ? GENERIC_READ : GENERIC_READ | GENERIC_WRITE;
    const DWORD creation = mode == Mode::Read        ? OPEN_EXISTING
                           : mode == Mode::ReadWrite ? OPEN_ALWAYS
                                                     : CREATE_ALWAYS;
    const HANDLE handle = ::CreateFileW(path.c_str(), access, kShareWithAll, nullptr, creation,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) throw_last_error("open " + path.string());
    handle_ = handle;
}

std::optional<File> File::open_exclusive(const std::filesystem::path& path) {
    // A share mode of 0 makes every other attempt to open the file fail.
    const HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        if (::GetLastError() == ERROR_SHARING_VIOLATION) return std::nullopt;
        throw_last_error("open " + path.string());
    }
    File file;
    file.handle_ = handle;
    return file;
}

std::string File::read_at(std::size_t size, std::uint64_t position) const {
    std::string buffer(size, '\0');
    std::size_t total = 0;
    while (total < size) {
        OVERLAPPED where = at_position(position + total);
        DWORD count = 0;
        if (!::ReadFile(handle_, buffer.data() + total, chunk_size(size - total), &count, &where)) {
            if (::GetLastError() == ERROR_HANDLE_EOF) break;
            throw_last_error("ReadFile");
        }
        if (count == 0) break;  // end of file
        total += count;
    }
    buffer.resize(total);
    return buffer;
}

void File::write_at(std::string_view data, std::uint64_t position) {
    while (!data.empty()) {
        OVERLAPPED where = at_position(position);
        DWORD written = 0;
        if (!::WriteFile(handle_, data.data(), chunk_size(data.size()), &written, &where)) {
            throw_last_error("WriteFile");
        }
        data.remove_prefix(written);
        position += written;
    }
}

void File::truncate(std::uint64_t size) {
    FILE_END_OF_FILE_INFO info{};
    info.EndOfFile.QuadPart = static_cast<LONGLONG>(size);
    if (!::SetFileInformationByHandle(handle_, FileEndOfFileInfo, &info, sizeof(info))) {
        throw_last_error("SetFileInformationByHandle");
    }
}

std::uint64_t File::size() const {
    LARGE_INTEGER size{};
    if (!::GetFileSizeEx(handle_, &size)) throw_last_error("GetFileSizeEx");
    return static_cast<std::uint64_t>(size.QuadPart);
}

void File::sync() const {
    // The Windows counterpart of fsync().
    if (!::FlushFileBuffers(handle_)) throw_last_error("FlushFileBuffers");
}

void File::close() {
    if (handle_ != kNoHandle) ::CloseHandle(handle_);
    handle_ = kNoHandle;
}

// Windows has no fsync() for directories. NTFS records creating and renaming
// files in its own journal instead.
void sync_directory(const std::filesystem::path&) {}

// File handles are not limited to a few hundred as they are on POSIX.
void raise_open_file_limit() {}

}  // namespace streamlog

#endif
