#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <iostream>
#include <optional>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#include "streamlog/args.hpp"
#include "streamlog/broker.hpp"
#include "streamlog/client.hpp"
#include "streamlog/server.hpp"

using namespace streamlog;
using Clock = std::chrono::steady_clock;

namespace {

// A broker inside this process, with its data in a temporary directory. The
// benchmark still talks to it over TCP.
class LocalBroker {
public:
    LocalBroker() {
        broker_.emplace(BrokerConfig{.data_dir = dir_});
        server_.emplace(*broker_, "127.0.0.1", 0);
    }
    ~LocalBroker() {
        server_.reset();
        broker_.reset();
        std::error_code ignored;
        std::filesystem::remove_all(dir_, ignored);
    }
    LocalBroker(const LocalBroker&) = delete;
    LocalBroker& operator=(const LocalBroker&) = delete;

    std::uint16_t port() const { return server_->port(); }

private:
    std::filesystem::path dir_ =
        std::filesystem::temp_directory_path() /
        ("streamlog-bench-" + std::to_string(std::random_device{}()));
    std::optional<Broker> broker_;
    std::optional<Server> server_;
};

double seconds_since(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

// Sends messages one at a time and returns each round trip in microseconds.
std::vector<double> produce(Client& client, const std::string& topic, std::uint32_t count,
                            const std::string& payload) {
    std::vector<double> latencies;
    latencies.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto start = Clock::now();
        client.produce(topic, 0, payload);
        latencies.push_back(seconds_since(start) * 1e6);
    }
    return latencies;
}

// Reads the topic from the start and returns the number of messages received.
std::uint64_t consume(Client& client, const std::string& topic) {
    std::uint64_t offset = 0;
    while (true) {
        const FetchResult result = client.fetch(topic, 0, offset, 1000);
        offset += result.records.size();
        if (offset == result.end_offset) return offset;
    }
}

void print_throughput(const char* name, std::uint64_t messages, std::size_t size, double seconds) {
    const double rate = static_cast<double>(messages) / seconds;
    std::cout << std::format("{}: {} messages in {:.2f} s = {:.0f} msgs/sec ({:.1f} MB/s)\n", name,
                             messages, seconds, rate, rate * static_cast<double>(size) / 1e6);
}

}  // namespace

int main(int argc, char** argv) {
    std::string host = "127.0.0.1";
    std::uint16_t port = 9092;
    std::uint32_t messages = 100'000;
    std::uint32_t size = 100;
    bool local = false;

    try {
        for (int i = 1; i < argc; ++i) {
            const std::string flag = argv[i];
            if (flag == "--local") {
                local = true;
                continue;
            }
            if (++i == argc) throw std::invalid_argument(flag + " needs a value");
            const std::string value = argv[i];
            if (flag == "--host") host = value;
            else if (flag == "--port") port = parse_number<std::uint16_t>(value);
            else if (flag == "--messages") messages = parse_number<std::uint32_t>(value);
            else if (flag == "--size") size = parse_number<std::uint32_t>(value);
            else throw std::invalid_argument("unknown option " + flag);
        }
        if (messages == 0) throw std::invalid_argument("--messages must be at least 1");
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n"
                  << "usage: streamlog-bench [--host 127.0.0.1] [--port 9092]\n"
                     "                       [--messages 100000] [--size 100]\n"
                     "       --local   start a temporary broker instead of connecting to one\n";
        return 2;
    }

    try {
        std::optional<LocalBroker> local_broker;
        if (local) {
            local_broker.emplace();
            host = "127.0.0.1";
            port = local_broker->port();
        }

        // A new topic for every run, so results do not depend on earlier ones.
        const std::string topic =
            "bench-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        Client client(host, port);
        client.create_topic(topic, 1);

        const auto start = Clock::now();
        std::vector<double> latencies = produce(client, topic, messages, std::string(size, 'x'));
        print_throughput("produce", messages, size, seconds_since(start));

        double total = 0;
        for (double latency : latencies) total += latency;
        std::ranges::sort(latencies);
        auto percentile = [&](double p) {
            return latencies[static_cast<std::size_t>(p * static_cast<double>(messages - 1))];
        };
        std::cout << std::format("latency: avg {:.1f} us, p50 {:.1f} us, p99 {:.1f} us, max {:.1f} us\n",
                                 total / messages, percentile(0.50), percentile(0.99),
                                 latencies.back());

        const auto consume_start = Clock::now();
        const std::uint64_t consumed = consume(client, topic);
        print_throughput("consume", consumed, size, seconds_since(consume_start));
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
    return 0;
}
