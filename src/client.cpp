#include "streamlog/client.hpp"

#include <cerrno>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

#include "streamlog/bytes.hpp"

namespace streamlog {
namespace {

UniqueFd connect_to(const std::string& host, std::uint16_t port) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* address = nullptr;
    const int error =
        ::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &address);
    if (error != 0) {
        throw std::runtime_error("cannot resolve " + host + ": " + ::gai_strerror(error));
    }

    UniqueFd socket(::socket(address->ai_family, address->ai_socktype, address->ai_protocol));
    const bool connected =
        socket.valid() && ::connect(socket.get(), address->ai_addr, address->ai_addrlen) == 0;
    const int saved_errno = errno;
    ::freeaddrinfo(address);
    if (!connected) {
        errno = saved_errno;
        throw_errno("connect to " + host + ":" + std::to_string(port));
    }

    const int on = 1;
    ::setsockopt(socket.get(), IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
    return socket;
}

void put_key(ByteWriter& out, const OffsetKey& key) {
    out.put_string(key.group);
    out.put_string(key.topic);
    out.put(key.partition);
}

}  // namespace

Client::Client(const std::string& host, std::uint16_t port) : socket_(connect_to(host, port)) {}

std::string Client::call(Opcode opcode, std::string_view payload) {
    send_frame(socket_.get(), static_cast<std::uint8_t>(opcode), payload);
    auto response = receive_frame(socket_.get());
    if (!response) throw std::runtime_error("broker closed the connection");

    const auto status = static_cast<Status>(response->type);
    if (status != Status::Ok) throw BrokerError(status, response->payload);
    return std::move(response->payload);
}

void Client::create_topic(std::string_view topic, std::uint32_t partitions) {
    ByteWriter out;
    out.put_string(topic);
    out.put(partitions);
    call(Opcode::CreateTopic, out.data());
}

std::uint64_t Client::produce(std::string_view topic, std::uint32_t partition,
                              std::string_view payload) {
    ByteWriter out;
    out.put_string(topic);
    out.put(partition);
    out.put_blob(payload);
    const std::string response = call(Opcode::Produce, out.data());
    return ByteReader(response).get<std::uint64_t>();
}

FetchResult Client::fetch(std::string_view topic, std::uint32_t partition, std::uint64_t offset,
                          std::uint32_t max_records) {
    ByteWriter out;
    out.put_string(topic);
    out.put(partition);
    out.put(offset);
    out.put(max_records);
    const std::string response = call(Opcode::Fetch, out.data());

    ByteReader in(response);
    FetchResult result;
    result.end_offset = in.get<std::uint64_t>();
    const auto count = in.get<std::uint32_t>();
    for (std::uint32_t i = 0; i < count; ++i) {
        Record record;
        record.offset = in.get<std::uint64_t>();
        record.timestamp_ms = in.get<std::uint64_t>();
        record.payload = in.get_blob();
        result.records.push_back(std::move(record));
    }
    return result;
}

void Client::commit_offset(const OffsetKey& key, std::uint64_t offset) {
    ByteWriter out;
    put_key(out, key);
    out.put(offset);
    call(Opcode::CommitOffset, out.data());
}

std::optional<std::uint64_t> Client::committed_offset(const OffsetKey& key) {
    ByteWriter out;
    put_key(out, key);
    const std::string response = call(Opcode::FetchOffset, out.data());

    ByteReader in(response);
    const bool found = in.get<std::uint8_t>() != 0;
    const auto offset = in.get<std::uint64_t>();
    return found ? std::optional(offset) : std::nullopt;
}

}  // namespace streamlog
