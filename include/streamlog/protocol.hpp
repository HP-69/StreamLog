#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "streamlog/socket.hpp"

namespace streamlog {

// Requests and responses share one frame format (big-endian):
//   [4B length][1B type][payload]
// `length` counts the type byte plus the payload. The type is an Opcode in a
// request and a Status in a response.
enum class Opcode : std::uint8_t {
    CreateTopic = 1,
    Produce = 2,
    Fetch = 3,
    CommitOffset = 4,
    FetchOffset = 5,
};

struct Frame {
    std::uint8_t type = 0;
    std::string payload;
};

// Leaves room for a full 1 MiB fetch plus the fields around it.
inline constexpr std::size_t kMaxFrameSize = 2 * 1024 * 1024;

// Both throw std::system_error on socket errors.
void send_frame(Socket& socket, std::uint8_t type, std::string_view payload);

// TCP is a byte stream without message boundaries, so this reads the length
// first and then exactly that many bytes. Returns nullopt if the peer closed
// the connection between two frames.
std::optional<Frame> receive_frame(Socket& socket);

}  // namespace streamlog
