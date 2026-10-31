#include "streamlog/server.hpp"

#include <chrono>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "streamlog/bytes.hpp"
#include "streamlog/log.hpp"

namespace streamlog {

Server::Server(Broker& broker, const std::string& host, std::uint16_t port)
    : broker_(broker), listener_(Socket::listen(host, port)), port_(listener_.local_port()) {
    accept_thread_ = std::thread([this] { accept_loop(); });
}

Server::~Server() {
    // 1. Stop taking new connections.
    stopping_ = true;
    accept_thread_.join();
    // 2. Unblock every thread that is waiting for a request, then join them all.
    for (Connection& connection : connections_) connection.socket.shutdown();
    for (Connection& connection : connections_) connection.thread.join();
}

void Server::accept_loop() {
    while (!stopping_) {
        // The timeout bounds how long it takes to notice `stopping_`.
        std::optional<Socket> client = listener_.accept(std::chrono::milliseconds(100));

        // Clean up after clients that have disconnected.
        std::erase_if(connections_, [](Connection& connection) {
            if (!connection.finished) return false;
            connection.thread.join();
            return true;
        });
        if (!client) continue;

        Connection& connection = connections_.emplace_back();
        connection.socket = std::move(*client);
        try {
            connection.thread = std::thread([this, &connection] { serve(connection); });
        } catch (const std::system_error& error) {
            // The OS refused another thread: drop this client, keep the rest.
            log(LogLevel::Warn, std::string("refused a client: ") + error.what());
            connections_.pop_back();
        }
    }
}

void Server::serve(Connection& connection) {
    Socket& socket = connection.socket;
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
            } catch (const std::invalid_argument&) {  // from ByteReader::expect_end
                status = Status::BadRequest;
                payload = "request is too long";
            } catch (const std::exception& error) {
                log(LogLevel::Error, std::string("request failed: ") + error.what());
                status = Status::InternalError;
                payload = "internal error";
            }
            send_frame(socket, static_cast<std::uint8_t>(status), payload);
        }
    } catch (const std::exception& error) {
        // The connection broke or sent garbage framing. Dropping this client
        // is all there is to do; the others are not affected.
        log(LogLevel::Debug, std::string("dropped a client: ") + error.what());
    }
    // Tell the peer now. The socket itself is closed when the accept thread
    // removes this entry, so the destructor never touches a reused handle.
    socket.shutdown();
    connection.finished = true;
}

std::string Server::handle(const Frame& request) {
    ByteReader in(request.payload);
    ByteWriter out;

    switch (static_cast<Opcode>(request.type)) {
        case Opcode::CreateTopic: {
            const auto topic = in.get_string();
            const auto partitions = in.get<std::uint32_t>();
            in.expect_end();
            broker_.create_topic(topic, partitions);
            break;
        }
        case Opcode::Produce: {
            const auto topic = in.get_string();
            const auto partition = in.get<std::uint32_t>();
            auto message = in.get_blob();
            in.expect_end();
            out.put(broker_.produce(topic, partition, std::move(message)));
            break;
        }
        case Opcode::Fetch: {
            const auto topic = in.get_string();
            const auto partition = in.get<std::uint32_t>();
            const auto offset = in.get<std::uint64_t>();
            const auto max_records = in.get<std::uint32_t>();
            in.expect_end();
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
            const auto offset = in.get<std::uint64_t>();
            in.expect_end();
            broker_.commit_offset(key, offset);
            break;
        }
        case Opcode::FetchOffset: {
            OffsetKey key{in.get_string(), in.get_string(), in.get<std::uint32_t>()};
            in.expect_end();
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
