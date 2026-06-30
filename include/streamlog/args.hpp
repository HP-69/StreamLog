#pragma once

#include <charconv>
#include <concepts>
#include <stdexcept>
#include <string>
#include <string_view>

namespace streamlog {

// Parses a whole command-line value. Unlike std::stoul it rejects "12abc",
// negative numbers and values that do not fit into T.
template <std::unsigned_integral T>
T parse_number(std::string_view text) {
    T value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        throw std::invalid_argument("not a valid number: " + std::string(text));
    }
    return value;
}

}  // namespace streamlog
