#include "streamlog/protocol.hpp"

#include <cerrno>
#include <stdexcept>
#include <sys/socket.h>

#include "streamlog/bytes.hpp"
#include "streamlog/file.hpp"

namespace streamlog {
namespace {

// Returns the number of bytes read, which is less than `size` only when the
// peer closed the connection.
std::size_t receive_all(int socket, char* data, std::size_t size) {
    std::size_t total = 0;
    while (total < size) {
        const ssize_t count = ::recv(socket, data + total, size - total, 0);
        if (count < 0) {
            if (errno == EINTR) continue;
            throw_errno("recv");
        }
        if (count == 0) break;
        total += static_cast<std::size_t>(count);
    }
    return total;
}

}  // namespace

void send_frame(int socket, std::uint8_t type, std::string_view payload) {
    ByteWriter writer;
    writer.reserve(5 + payload.size());
    writer.put(static_cast<std::uint32_t>(1 + payload.size()));
    writer.put(type);
    writer.put_raw(payload);

    std::string_view data = writer.data();
    while (!data.empty()) {
        // MSG_NOSIGNAL: a closed connection gives an error, not a SIGPIPE.
        const ssize_t sent = ::send(socket, data.data(), data.size(), MSG_NOSIGNAL);
        if (sent < 0) {
            if (errno == EINTR) continue;
            throw_errno("send");
        }
        data.remove_prefix(static_cast<std::size_t>(sent));
    }
}

std::optional<Frame> receive_frame(int socket) {
    char prefix[4];
    const std::size_t received = receive_all(socket, prefix, sizeof(prefix));
    if (received == 0) return std::nullopt;
    if (received < sizeof(prefix)) throw std::runtime_error("connection closed inside a frame");

    // Validate before allocating: the length comes from the network.
    const auto length = ByteReader({prefix, sizeof(prefix)}).get<std::uint32_t>();
    if (length == 0 || length > kMaxFrameSize) throw std::runtime_error("invalid frame length");

    std::string body(length, '\0');
    if (receive_all(socket, body.data(), length) < length) {
        throw std::runtime_error("connection closed inside a frame");
    }
    Frame frame{static_cast<std::uint8_t>(body[0]), {}};
    frame.payload = body.substr(1);
    return frame;
}

}  // namespace streamlog
