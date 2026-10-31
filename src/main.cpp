#include <atomic>
#include <chrono>
#include <csignal>
#include <exception>
#include <iostream>
#include <thread>

#include "streamlog/broker.hpp"
#include "streamlog/log.hpp"
#include "streamlog/server.hpp"
#include "streamlog/server_config.hpp"

using namespace streamlog;

namespace {

constexpr const char* kUsage =
    "usage: streamlog-server [--host 127.0.0.1] [--port 9092] [--data-dir ./data]\n"
    "                        [--max-segment-bytes 10485760] [--flush-interval-ms 1000]\n"
    "                        [--log-level debug|info|warn|error] [--config <file>]\n";

// A signal handler may do very little safely, so it only sets a flag.
std::atomic<bool> stop_requested = false;
void request_stop(int) { stop_requested = true; }

}  // namespace

int main(int argc, char** argv) {
    ServerConfig config;
    try {
        config = parse_server_args({argv + 1, argv + argc});
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n" << kUsage;
        return 2;
    }
    set_log_level(config.log_level);

    std::signal(SIGINT, request_stop);  // Ctrl+C
    std::signal(SIGTERM, request_stop);
#ifdef _WIN32
    std::signal(SIGBREAK, request_stop);  // Ctrl+Break
#endif
    raise_open_file_limit();

    try {
        Broker broker(config.broker);
        Server server(broker, config.host, config.port);
        std::cout << "StreamLog listening on " << config.host << ":" << server.port() << ", data in "
                  << config.broker.data_dir.string() << std::endl;

        while (!stop_requested) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        std::cout << "shutting down" << std::endl;
        // Destructors run in reverse order: first the server closes all
        // connections, then the broker does its final flush.
    } catch (const std::exception& error) {
        log(LogLevel::Error, error.what());
        return 1;
    }
    return 0;
}
