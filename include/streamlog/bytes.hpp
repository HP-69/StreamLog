#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace streamlog {

// Integers are stored big-endian both on disk and on the wire, so the format
// does not depend on the CPU that wrote it.

// Appends integers and byte strings to a growing buffer.
class ByteWriter {
public:
    template <std::unsigned_integral T>
    void put(T value) {
        for (int shift = (sizeof(T) - 1) * 8; shift >= 0; shift -= 8) {
            buffer_.push_back(static_cast<char>((value >> shift) & 0xFF));
        }
    }

    void put_raw(std::string_view data) { buffer_.append(data); }

    // [2B length][bytes] - used for names.
    void put_string(std::string_view text) {
        if (text.size() > UINT16_MAX) throw std::length_error("string too long");
        put(static_cast<std::uint16_t>(text.size()));
        put_raw(text);
    }

    // [4B length][bytes] - used for message payloads.
    void put_blob(std::string_view data) {
        if (data.size() > UINT32_MAX) throw std::length_error("blob too long");
        put(static_cast<std::uint32_t>(data.size()));
        put_raw(data);
    }

    void reserve(std::size_t bytes) { buffer_.reserve(bytes); }
    const std::string& data() const { return buffer_; }
    std::string take() { return std::move(buffer_); }

private:
    std::string buffer_;
};

// Reads the same values back. Every read is bounds-checked because the input
// may come from an untrusted client or a damaged file.
class ByteReader {
public:
    explicit ByteReader(std::string_view data) : data_(data) {}

    template <std::unsigned_integral T>
    T get() {
        T value = 0;
        for (char c : get_raw(sizeof(T))) {
            value = static_cast<T>((static_cast<std::uint64_t>(value) << 8) |
                                   static_cast<unsigned char>(c));
        }
        return value;
    }

    std::string_view get_raw(std::size_t size) {
        if (size > data_.size()) throw std::out_of_range("unexpected end of data");
        std::string_view result = data_.substr(0, size);
        data_.remove_prefix(size);
        return result;
    }

    std::string get_string() { return std::string(get_raw(get<std::uint16_t>())); }
    std::string get_blob() { return std::string(get_raw(get<std::uint32_t>())); }

    bool empty() const { return data_.empty(); }

    // Call after the last field: leftover bytes mean the sender disagrees about
    // the format.
    void expect_end() const {
        if (!empty()) throw std::invalid_argument("unexpected data after the last field");
    }

private:
    std::string_view data_;
};

}  // namespace streamlog
