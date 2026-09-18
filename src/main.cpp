#include <csignal>
#include <iostream>
#include <pthread.h>
#include <string>

#include "streamlog/args.hpp"
#include "streamlog/broker.hpp"
#include "streamlog/server.hpp"

using namespace streamlog;

namespace {

constexpr const char* kUsage =
    "usage: streamlog-server [--host 127.0.0.1] [--port 9092] [--data-dir ./data]\n"
    "                        [--max-segment-bytes 10485760] [--flush-interval-ms 1000]\n";

}  // namespace

int main(int argc, char** argv) {
    BrokerConfig config;
    std::string host = "127.0.0.1";  // there is no authentication, so stay local by default
    std::uint16_t port = 9092;

    try {
        for (int i = 1; i < argc; i += 2) {
            const std::string flag = argv[i];
            if (i + 1 == argc) throw std::invalid_argument(flag + " needs a value");
            const std::string value = argv[i + 1];
            if (flag == "--host") host = value;
            else if (flag == "--port") port = parse_number<std::uint16_t>(value);
            else if (flag == "--data-dir") config.data_dir = value;
            else if (flag == "--max-segment-bytes")
                config.max_segment_bytes = parse_number<std::uint64_t>(value);
            else if (flag == "--flush-interval-ms")
                config.flush_interval = std::chrono::milliseconds(parse_number<std::uint32_t>(value));
            else throw std::invalid_argument("unknown option " + flag);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n" << kUsage;
        return 2;
    }

    // Block the signals before any thread starts (threads inherit the mask).
    // They are then picked up by sigwait() below, so no signal handler is needed.
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    ::pthread_sigmask(SIG_BLOCK, &signals, nullptr);

    raise_open_file_limit();

    try {
        Broker broker(config);
        Server server(broker, host, port);
        std::cout << "StreamLog listening on " << host << ":" << server.port() << ", data in "
                  << config.data_dir.string() << std::endl;

        int signal = 0;
        ::sigwait(&signals, &signal);
        std::cout << "shutting down" << std::endl;
        // Destructors run in reverse order: first the server closes all
        // connections, then the broker does its final flush.
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
    return 0;
}
