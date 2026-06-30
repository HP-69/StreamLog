#include <iostream>
#include <string>
#include <vector>

#include "streamlog/args.hpp"
#include "streamlog/client.hpp"

using namespace streamlog;

namespace {

constexpr const char* kUsage =
    "usage: streamlog-cli [--host 127.0.0.1] [--port 9092] <command>\n"
    "\n"
    "commands:\n"
    "  create  <topic> <partitions>\n"
    "  produce <topic> <partition> [message...]   without a message: one per stdin line\n";

struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

void create(Client& client, const std::vector<std::string>& args) {
    if (args.size() != 2) throw UsageError("create needs <topic> <partitions>");
    client.create_topic(args[0], parse_number<std::uint32_t>(args[1]));
    std::cout << "created " << args[0] << "\n";
}

void produce(Client& client, const std::vector<std::string>& args) {
    if (args.size() < 2) throw UsageError("produce needs <topic> <partition>");
    const auto partition = parse_number<std::uint32_t>(args[1]);
    auto send = [&](const std::string& message) {
        std::cout << "offset " << client.produce(args[0], partition, message) << "\n";
    };

    for (std::size_t i = 2; i < args.size(); ++i) send(args[i]);
    if (args.size() == 2) {
        for (std::string line; std::getline(std::cin, line);) send(line);
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::string host = "127.0.0.1";
    std::uint16_t port = 9092;
    std::vector<std::string> args(argv + 1, argv + argc);

    try {
        while (args.size() >= 2 && args[0].starts_with("--")) {
            if (args[0] == "--host") host = args[1];
            else if (args[0] == "--port") port = parse_number<std::uint16_t>(args[1]);
            else throw UsageError("unknown option " + args[0]);
            args.erase(args.begin(), args.begin() + 2);
        }
        if (args.empty()) throw UsageError("missing command");
        const std::string command = args[0];
        args.erase(args.begin());

        void (*run)(Client&, const std::vector<std::string>&) = nullptr;
        if (command == "create") run = create;
        else if (command == "produce") run = produce;
        else throw UsageError("unknown command " + command);

        Client client(host, port);
        run(client, args);
    } catch (const UsageError& error) {
        std::cerr << error.what() << "\n\n" << kUsage;
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
    return 0;
}
