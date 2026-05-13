#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "streamlog/error.hpp"
#include "streamlog/file.hpp"
#include "streamlog/offset_store.hpp"
#include "streamlog/partition.hpp"
#include "streamlog/protocol.hpp"

namespace streamlog {

// A blocking connection to a broker. Methods throw BrokerError if the broker
// rejects the request. Not thread-safe: use one Client per thread.
class Client {
public:
    Client(const std::string& host, std::uint16_t port);

    void create_topic(std::string_view topic, std::uint32_t partitions);
    std::uint64_t produce(std::string_view topic, std::uint32_t partition,
                          std::string_view payload);
    FetchResult fetch(std::string_view topic, std::uint32_t partition, std::uint64_t offset,
                      std::uint32_t max_records);
    void commit_offset(const OffsetKey& key, std::uint64_t offset);
    std::optional<std::uint64_t> committed_offset(const OffsetKey& key);

private:
    // Sends one request and returns the payload of a successful response.
    std::string call(Opcode opcode, std::string_view payload);

    UniqueFd socket_;
};

}  // namespace streamlog
