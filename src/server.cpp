#include "streamlog/server.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <iostream>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <system_error>
#include <unistd.h>

#include "streamlog/bytes.hpp"

namespace streamlog {
namespace {

UniqueFd listen_on(const std::string& host, std::uint16_t port) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    if (::inet_pton(AF_INET, host.c_str(), &address.sin_addr) != 1) {
        throw std::invalid_argument("not an IPv4 address: " + host);
    }

    UniqueFd listener(::socket(AF_INET, SOCK_STREAM, 0));
    if (!listener.valid()) throw_errno("socket");
    // Allows an immediate restart while old connections are in TIME_WAIT.
    const int on = 1;
    ::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));

    if (::bind(listener.get(), reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
        throw_errno("bind " + host + ":" + std::to_string(port));
    }
    if (::listen(listener.get(), SOMAXCONN) < 0) throw_errno("listen");
    return listener;
}

std::uint16_t bound_port(int socket) {
    sockaddr_in address{};
    socklen_t size = sizeof(address);
    if (::getsockname(socket, reinterpret_cast<sockaddr*>(&address), &size) < 0) {
        throw_errno("getsockname");
    }
    return ntohs(address.sin_port);
}

}  // namespace

Server::Server(Broker& broker, const std::string& host, std::uint16_t port)
    : broker_(broker), listener_(listen_on(host, port)), port_(bound_port(listener_.get())) {
    int fds[2];
    if (::pipe(fds) < 0) throw_errno("pipe");
    stop_read_ = UniqueFd(fds[0]);
    stop_write_ = UniqueFd(fds[1]);
    accept_thread_ = std::thread([this] { accept_loop(); });
}

Server::~Server() {
    // 1. Stop taking new connections.
    stop_write_.reset();
    accept_thread_.join();
    // 2. Unblock every thread waiting in recv(), then wait for all of them.
    //    shutdown() is used because close() would not wake a blocked thread.
    for (Connection& connection : connections_) ::shutdown(connection.socket.get(), SHUT_RDWR);
    for (Connection& connection : connections_) connection.thread.join();
}

void Server::accept_loop() {
    while (true) {
        pollfd fds[2] = {{listener_.get(), POLLIN, 0}, {stop_read_.get(), POLLIN, 0}};
        if (::poll(fds, 2, -1) < 0) {
            if (errno == EINTR) continue;
            std::cerr << "poll failed, no longer accepting connections\n";
            return;
        }
        if (fds[1].revents != 0) return;

        // Clean up after clients that have left since the last connection.
        std::erase_if(connections_, [](Connection& connection) {
            if (!connection.finished) return false;
            connection.thread.join();
            return true;
        });

        UniqueFd socket(::accept(listener_.get(), nullptr, nullptr));
        if (!socket.valid()) {
            // Most likely out of file descriptors. Wait instead of spinning.
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            continue;
        }
        // Responses are small; do not let Nagle's algorithm hold them back.
        const int on = 1;
        ::setsockopt(socket.get(), IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));

        Connection& connection = connections_.emplace_back();
        connection.socket = std::move(socket);
        try {
            connection.thread = std::thread([this, &connection] { serve(connection); });
        } catch (const std::system_error&) {
            // The OS refused another thread: drop this client, keep the rest.
            connections_.pop_back();
        }
    }
}

void Server::serve(Connection& connection) {
    const int socket = connection.socket.get();
    try {
        while (auto request = receive_frame(socket)) {
            Status status = Status::Ok;
            std::string payload;
            try {
                payload = handle(*request);
            } catch (const BrokerError& error) {
                status = error.status();
                payload = error.what();
            } catch (const std::out_of_range&) {  // from ByteReader
                status = Status::BadRequest;
                payload = "request is too short";
            } catch (const std::exception& error) {
                std::cerr << "request failed: " << error.what() << "\n";
                status = Status::InternalError;
                payload = "internal error";
            }
            send_frame(socket, static_cast<std::uint8_t>(status), payload);
        }
    } catch (const std::exception&) {
        // The connection broke or sent garbage framing. Dropping this client
        // is all there is to do; the others are not affected.
    }
    // Tell the peer now. The descriptor itself is closed when the accept thread
    // removes this entry, so its number cannot be reused too early.
    ::shutdown(socket, SHUT_RDWR);
    connection.finished = true;
}

std::string Server::handle(const Frame& request) {
    ByteReader in(request.payload);
    ByteWriter out;

    switch (static_cast<Opcode>(request.type)) {
        case Opcode::CreateTopic: {
            const auto topic = in.get_string();
            const auto partitions = in.get<std::uint32_t>();
            broker_.create_topic(topic, partitions);
            break;
        }
        case Opcode::Produce: {
            const auto topic = in.get_string();
            const auto partition = in.get<std::uint32_t>();
            out.put(broker_.produce(topic, partition, in.get_blob()));
            break;
        }
        case Opcode::Fetch: {
            const auto topic = in.get_string();
            const auto partition = in.get<std::uint32_t>();
            const auto offset = in.get<std::uint64_t>();
            const auto max_records = in.get<std::uint32_t>();
            const FetchResult result = broker_.fetch(topic, partition, offset, max_records);

            out.put(result.end_offset);
            out.put(static_cast<std::uint32_t>(result.records.size()));
            for (const Record& record : result.records) {
                out.put(record.offset);
                out.put(record.timestamp_ms);
                out.put_blob(record.payload);
            }
            break;
        }
        case Opcode::CommitOffset: {
            OffsetKey key{in.get_string(), in.get_string(), in.get<std::uint32_t>()};
            broker_.commit_offset(key, in.get<std::uint64_t>());
            break;
        }
        case Opcode::FetchOffset: {
            OffsetKey key{in.get_string(), in.get_string(), in.get<std::uint32_t>()};
            const auto offset = broker_.committed_offset(key);
            out.put(static_cast<std::uint8_t>(offset.has_value()));
            out.put(offset.value_or(0));
            break;
        }
        default:
            throw BrokerError(Status::BadRequest, "unknown opcode");
    }
    return out.take();
}

}  // namespace streamlog
