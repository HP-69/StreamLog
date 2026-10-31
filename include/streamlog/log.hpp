#pragma once

#include <string_view>

namespace streamlog {

enum class LogLevel { Debug, Info, Warn, Error };

// Accepts "debug", "info", "warn" and "error"; throws std::invalid_argument
// for anything else.
LogLevel parse_log_level(std::string_view name);

// Messages below this level are dropped. The default is Info.
void set_log_level(LogLevel level);

// Writes one line to stderr. Safe to call from several threads.
void log(LogLevel level, std::string_view message);

}  // namespace streamlog
