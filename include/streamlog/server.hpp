#pragma once

#include <atomic>
#include <cstdint>
#include <list>
#include <string>
#include <thread>

#include "streamlog/broker.hpp"
#include "streamlog/protocol.hpp"

namespace streamlog {

// TCP front end of the broker: one thread accepts connections, and every
// connection gets its own thread that handles requests one after another.
class Server {
public:
    // Starts listening right away. Port 0 lets the OS pick a free port.
    Server(Broker& broker, const std::string& host, std::uint16_t port);
    ~Server();

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    std::uint16_t port() const { return port_; }

private:
    struct Connection {
        Socket socket;
        std::thread thread;
        std::atomic<bool> finished = false;
    };

    void accept_loop();
    void serve(Connection& connection);
    std::string handle(const Frame& request);

    Broker& broker_;
    Socket listener_;
    std::uint16_t port_ = 0;

    std::atomic<bool> stopping_ = false;

    // Only touched by the accept thread, and by the destructor after that
    // thread has been joined. So it needs no mutex.
    std::list<Connection> connections_;
    std::thread accept_thread_;
};

}  // namespace streamlog
