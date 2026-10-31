#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "streamlog/broker.hpp"
#include "streamlog/log.hpp"

namespace streamlog {

// Everything streamlog-server can be told. The defaults are ready to use.
struct ServerConfig {
    std::string host = "127.0.0.1";  // there is no authentication, so stay local by default
    std::uint16_t port = 9092;
    LogLevel log_level = LogLevel::Info;
    BrokerConfig broker;

    // Sets one option by name, for example ("port", "9092"). The names are the
    // same in the config file and, with "--" in front, on the command line.
    void set(std::string_view name, std::string_view value);

    // Reads "name = value" lines. Blank lines and lines starting with '#' are
    // skipped.
    void load_file(const std::filesystem::path& path);
};

// Reads the command line without the program name. Options given there win over
// the file named by --config, whatever their order.
// Throws std::exception with a readable message if something is wrong.
ServerConfig parse_server_args(const std::vector<std::string>& args);

}  // namespace streamlog
