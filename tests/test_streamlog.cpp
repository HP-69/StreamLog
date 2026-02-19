#include <gtest/gtest.h>

#include "streamlog/bytes.hpp"
#include "streamlog/crc32.hpp"

using namespace streamlog;

// --- Checksums ---------------------------------------------------------------

TEST(Crc32, MatchesKnownVector) {
    // The standard check value for CRC-32.
    EXPECT_EQ(crc32("123456789"), 0xCBF43926u);
    EXPECT_EQ(crc32(""), 0u);
}

// --- Byte encoding -----------------------------------------------------------

TEST(Bytes, RoundTripsAllFieldTypes) {
    ByteWriter writer;
    writer.put(std::uint8_t{7});
    writer.put(std::uint32_t{0xDEADBEEF});
    writer.put(std::uint64_t{1} << 40);
    writer.put_string("orders");
    writer.put_blob("payload");

    ByteReader reader(writer.data());
    EXPECT_EQ(reader.get<std::uint8_t>(), 7);
    EXPECT_EQ(reader.get<std::uint32_t>(), 0xDEADBEEF);
    EXPECT_EQ(reader.get<std::uint64_t>(), std::uint64_t{1} << 40);
    EXPECT_EQ(reader.get_string(), "orders");
    EXPECT_EQ(reader.get_blob(), "payload");
    EXPECT_TRUE(reader.empty());
}

TEST(Bytes, IntegersAreBigEndian) {
    ByteWriter writer;
    writer.put(std::uint32_t{0x01020304});
    EXPECT_EQ(writer.data(), std::string("\x01\x02\x03\x04"));
}

TEST(Bytes, ReadingPastTheEndThrows) {
    ByteReader reader("abc");
    EXPECT_THROW(reader.get<std::uint32_t>(), std::out_of_range);
}
