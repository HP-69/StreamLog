#include "streamlog/server_config.hpp"

#include <chrono>
#include <cstddef>
#include <fstream>
#include <stdexcept>
#include <utility>

#include "streamlog/args.hpp"

namespace streamlog {
namespace {

// '\r' is included so that files with Windows line endings work everywhere.
std::string_view trim(std::string_view text) {
    constexpr std::string_view kBlank = " \t\r";
    const std::size_t first = text.find_first_not_of(kBlank);
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(kBlank) - first + 1);
}

}  // namespace

void ServerConfig::set(std::string_view name, std::string_view value) {
    if (value.empty()) throw std::invalid_argument(std::string(name) + " needs a value");

    if (name == "host") {
        host = value;
    } else if (name == "port") {
        port = parse_number<std::uint16_t>(value);
    } else if (name == "data-dir") {
        broker.data_dir = value;
    } else if (name == "max-segment-bytes") {
        broker.max_segment_bytes = parse_number<std::uint64_t>(value);
    } else if (name == "flush-interval-ms") {
        const auto interval = parse_number<std::uint32_t>(value);
        // Zero would keep the flusher thread spinning.
        if (interval == 0) throw std::invalid_argument("flush-interval-ms must be at least 1");
        broker.flush_interval = std::chrono::milliseconds(interval);
    } else if (name == "log-level") {
        log_level = parse_log_level(value);
    } else {
        throw std::invalid_argument("unknown option " + std::string(name));
    }
}

void ServerConfig::load_file(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file) throw std::runtime_error("cannot open config file " + path.string());

    int number = 0;
    for (std::string line; std::getline(file, line);) {
        ++number;
        const std::string_view text = trim(line);
        if (text.empty() || text.front() == '#') continue;
        try {
            const std::size_t equals = text.find('=');
            if (equals == std::string_view::npos) {
                throw std::invalid_argument("expected name = value");
            }
            set(trim(text.substr(0, equals)), trim(text.substr(equals + 1)));
        } catch (const std::invalid_argument& error) {
            throw std::invalid_argument(path.string() + ":" + std::to_string(number) + ": " +
                                        error.what());
        }
    }
    if (file.bad()) throw std::runtime_error("cannot read config file " + path.string());
}

ServerConfig parse_server_args(const std::vector<std::string>& args) {
    ServerConfig config;
    std::vector<std::pair<std::string_view, std::string_view>> options;
    for (std::size_t i = 0; i < args.size(); i += 2) {
        const std::string_view flag = args[i];
        if (!flag.starts_with("--")) throw std::invalid_argument("unknown option " + args[i]);
        if (i + 1 == args.size()) throw std::invalid_argument(args[i] + " needs a value");
        if (flag == "--config") config.load_file(args[i + 1]);
        else options.emplace_back(flag.substr(2), args[i + 1]);
    }
    for (const auto& [name, value] : options) config.set(name, value);
    return config;
}

}  // namespace streamlog
