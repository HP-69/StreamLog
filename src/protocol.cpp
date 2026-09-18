#include "streamlog/protocol.hpp"

#include <stdexcept>

#include "streamlog/bytes.hpp"

namespace streamlog {

void send_frame(Socket& socket, std::uint8_t type, std::string_view payload) {
    ByteWriter writer;
    writer.reserve(5 + payload.size());
    writer.put(static_cast<std::uint32_t>(1 + payload.size()));
    writer.put(type);
    writer.put_raw(payload);

    socket.send_all(writer.data());
}

std::optional<Frame> receive_frame(Socket& socket) {
    char prefix[4];
    const std::size_t received = socket.receive_all(prefix, sizeof(prefix));
    if (received == 0) return std::nullopt;
    if (received < sizeof(prefix)) throw std::runtime_error("connection closed inside a frame");

    // Validate before allocating: the length comes from the network.
    const auto length = ByteReader({prefix, sizeof(prefix)}).get<std::uint32_t>();
    if (length == 0 || length > kMaxFrameSize) throw std::runtime_error("invalid frame length");

    std::string body(length, '\0');
    if (socket.receive_all(body.data(), length) < length) {
        throw std::runtime_error("connection closed inside a frame");
    }
    Frame frame{static_cast<std::uint8_t>(body[0]), {}};
    frame.payload = body.substr(1);
    return frame;
}

}  // namespace streamlog
