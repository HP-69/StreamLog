#include "streamlog/log.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>

namespace streamlog {
namespace {

// Indexed by LogLevel.
constexpr std::array<std::string_view, 4> kNames = {"debug", "info", "warn", "error"};

std::atomic<LogLevel> minimum_level = LogLevel::Info;

}  // namespace

LogLevel parse_log_level(std::string_view name) {
    for (std::size_t i = 0; i < kNames.size(); ++i) {
        if (kNames[i] == name) return static_cast<LogLevel>(i);
    }
    throw std::invalid_argument("log level must be debug, info, warn or error, not " +
                                std::string(name));
}

void set_log_level(LogLevel level) { minimum_level = level; }

void log(LogLevel level, std::string_view message) {
    if (level < minimum_level) return;
    // Build the whole line first, so lines from different threads do not mix.
    std::string line = "[";
    line += kNames[static_cast<std::size_t>(level)];
    line += "] ";
    line += message;
    line += '\n';
    std::cerr << line;
}

}  // namespace streamlog
