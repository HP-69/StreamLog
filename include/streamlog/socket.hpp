#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace streamlog {

// A TCP socket that closes itself. Uses Winsock on Windows and BSD sockets
// elsewhere; the few differences are handled at the top of socket.cpp.
// Methods throw std::system_error on failure.
class Socket {
public:
    static Socket connect(const std::string& host, std::uint16_t port);
    // Port 0 lets the OS pick a free port.
    static Socket listen(const std::string& ipv4_address, std::uint16_t port);

    Socket() = default;
    ~Socket();

    Socket(Socket&& other) noexcept : handle_(std::exchange(other.handle_, kNoHandle)) {}
    Socket& operator=(Socket&& other) noexcept {
        std::swap(handle_, other.handle_);
        return *this;
    }

    // Waits for a client. Returns nullopt if none arrived within the timeout.
    std::optional<Socket> accept(std::chrono::milliseconds timeout);

    std::uint16_t local_port() const;

    void send_all(std::string_view data);
    // Returns less than `size` bytes only if the peer closed the connection.
    std::size_t receive_all(char* data, std::size_t size);

    // Ends the connection but keeps the handle. Safe to call from another
    // thread: it wakes up a thread that is blocked in receive_all().
    void shutdown();

private:
    // Wide enough for both an int and a Windows SOCKET.
    using Handle = std::intptr_t;
    static constexpr Handle kNoHandle = -1;

    explicit Socket(Handle handle) : handle_(handle) {}

    Handle handle_ = kNoHandle;
};

}  // namespace streamlog
