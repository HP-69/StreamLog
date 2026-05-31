#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

namespace streamlog {

// First byte of every response. Anything other than Ok carries a message.
enum class Status : std::uint8_t {
    Ok = 0,
    BadRequest = 1,
    UnknownTopic = 2,  // the topic or the partition does not exist
    TopicExists = 3,
    OffsetOutOfRange = 4,
    InternalError = 5,
};

// An error that is reported to the client instead of ending the broker.
class BrokerError : public std::runtime_error {
public:
    BrokerError(Status status, const std::string& message)
        : std::runtime_error(message), status_(status) {}

    Status status() const { return status_; }

private:
    Status status_;
};

}  // namespace streamlog
