#include "streamlog/socket.hpp"

#include <memory>
#include <stdexcept>
#include <system_error>
#include <thread>

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>

namespace {
using NativeSocket = SOCKET;
using SocketLength = int;
constexpr int kSendFlags = 0;
constexpr int kShutdownBoth = SD_BOTH;
// On Windows SO_REUSEADDR would let another program take over the port.
constexpr int kListenOption = SO_EXCLUSIVEADDRUSE;

int last_error() { return ::WSAGetLastError(); }
bool was_interrupted() { return false; }
int poll_sockets(pollfd* fds, int count, int timeout_ms) { return ::WSAPoll(fds, count, timeout_ms); }

bool set_blocking(SOCKET socket, bool blocking) {
    u_long non_blocking = blocking ? 0 : 1;
    return ::ioctlsocket(socket, FIONBIO, &non_blocking) == 0;
}

// Winsock has to be started once per process before the first socket call.
void start_networking() {
    static const int result = [] {
        WSADATA data;
        return ::WSAStartup(MAKEWORD(2, 2), &data);
    }();
    if (result != 0) throw std::system_error(result, std::system_category(), "WSAStartup");
}
}  // namespace

#else

#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
using NativeSocket = int;
using SocketLength = std::size_t;
constexpr int kSendFlags = MSG_NOSIGNAL;  // report a closed peer as an error, not SIGPIPE
constexpr int kShutdownBoth = SHUT_RDWR;
// Allows an immediate restart while old connections are in TIME_WAIT.
constexpr int kListenOption = SO_REUSEADDR;

int last_error() { return errno; }
bool was_interrupted() { return errno == EINTR; }
int poll_sockets(pollfd* fds, int count, int timeout_ms) {
    return ::poll(fds, static_cast<nfds_t>(count), timeout_ms);
}
bool set_blocking(int socket, bool blocking) {
    const int flags = ::fcntl(socket, F_GETFL);
    if (flags < 0) return false;
    return ::fcntl(socket, F_SETFL, blocking ? flags & ~O_NONBLOCK : flags | O_NONBLOCK) == 0;
}
void start_networking() {}
}  // namespace

#endif

namespace streamlog {
namespace {

[[noreturn]] void throw_last_error(const std::string& what) {
    throw std::system_error(last_error(), std::system_category(), what);
}

void enable(std::intptr_t socket, int level, int option) {
    const int on = 1;
    ::setsockopt(static_cast<NativeSocket>(socket), level, option,
                 reinterpret_cast<const char*>(&on), sizeof(on));
}

}  // namespace

Socket Socket::connect(const std::string& host, std::uint16_t port) {
    start_networking();
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    if (::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &found) != 0) {
        throw std::runtime_error("cannot resolve " + host);
    }
    const std::unique_ptr<addrinfo, decltype(&::freeaddrinfo)> address(found, &::freeaddrinfo);

    Socket socket(static_cast<Handle>(::socket(AF_INET, SOCK_STREAM, 0)));
    if (socket.handle_ == kNoHandle) throw_last_error("socket");
    if (::connect(static_cast<NativeSocket>(socket.handle_), address->ai_addr,
                  static_cast<socklen_t>(address->ai_addrlen)) != 0) {
        throw_last_error("connect to " + host + ":" + std::to_string(port));
    }
    // Messages are small; do not let Nagle's algorithm hold them back.
    enable(socket.handle_, IPPROTO_TCP, TCP_NODELAY);
    return socket;
}

Socket Socket::listen(const std::string& ipv4_address, std::uint16_t port) {
    start_networking();
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    if (::inet_pton(AF_INET, ipv4_address.c_str(), &address.sin_addr) != 1) {
        throw std::invalid_argument("not an IPv4 address: " + ipv4_address);
    }

    Socket socket(static_cast<Handle>(::socket(AF_INET, SOCK_STREAM, 0)));
    if (socket.handle_ == kNoHandle) throw_last_error("socket");
    enable(socket.handle_, SOL_SOCKET, kListenOption);
    const auto native = static_cast<NativeSocket>(socket.handle_);
    if (::bind(native, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        throw_last_error("bind " + ipv4_address + ":" + std::to_string(port));
    }
    if (::listen(native, SOMAXCONN) != 0) throw_last_error("listen");
    // A client can vanish between poll() and accept(). A blocking accept() would
    // then wait for the next client and ignore the timeout.
    if (!set_blocking(native, false)) throw_last_error("make listener non-blocking");
    return socket;
}

Socket::~Socket() {
    if (handle_ == kNoHandle) return;
#ifdef _WIN32
    ::closesocket(static_cast<NativeSocket>(handle_));
#else
    ::close(static_cast<NativeSocket>(handle_));
#endif
}

std::optional<Socket> Socket::accept(std::chrono::milliseconds timeout) {
    pollfd fd{};
    fd.fd = static_cast<NativeSocket>(handle_);
    fd.events = POLLIN;
    if (poll_sockets(&fd, 1, static_cast<int>(timeout.count())) <= 0) return std::nullopt;

    Socket client(static_cast<Handle>(
        ::accept(static_cast<NativeSocket>(handle_), nullptr, nullptr)));
    if (client.handle_ == kNoHandle) {
        // The client is gone already, or the process is out of file descriptors.
        // Wait instead of spinning.
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        return std::nullopt;
    }
    // Windows and macOS copy the listener's non-blocking mode; Linux does not.
    if (!set_blocking(static_cast<NativeSocket>(client.handle_), true)) return std::nullopt;
    enable(client.handle_, IPPROTO_TCP, TCP_NODELAY);
    return client;
}

std::uint16_t Socket::local_port() const {
    sockaddr_in address{};
    socklen_t size = sizeof(address);
    if (::getsockname(static_cast<NativeSocket>(handle_), reinterpret_cast<sockaddr*>(&address),
                      &size) != 0) {
        throw_last_error("getsockname");
    }
    return ntohs(address.sin_port);
}

void Socket::send_all(std::string_view data) {
    while (!data.empty()) {
        const auto sent = ::send(static_cast<NativeSocket>(handle_), data.data(),
                                 static_cast<SocketLength>(data.size()), kSendFlags);
        if (sent < 0) {
            if (was_interrupted()) continue;
            throw_last_error("send");
        }
        data.remove_prefix(static_cast<std::size_t>(sent));
    }
}

std::size_t Socket::receive_all(char* data, std::size_t size) {
    std::size_t total = 0;
    while (total < size) {
        const auto count = ::recv(static_cast<NativeSocket>(handle_), data + total,
                                  static_cast<SocketLength>(size - total), 0);
        if (count < 0) {
            if (was_interrupted()) continue;
            throw_last_error("recv");
        }
        if (count == 0) break;
        total += static_cast<std::size_t>(count);
    }
    return total;
}

void Socket::shutdown() {
    ::shutdown(static_cast<NativeSocket>(handle_), kShutdownBoth);
#ifdef _WIN32
    // Unlike on POSIX, a recv() that is already waiting has to be cancelled.
    ::CancelIoEx(reinterpret_cast<HANDLE>(handle_), nullptr);
#endif
}

}  // namespace streamlog
