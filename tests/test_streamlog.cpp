#include <gtest/gtest.h>

#include "streamlog/crc32.hpp"

using namespace streamlog;

// --- Checksums ---------------------------------------------------------------

TEST(Crc32, MatchesKnownVector) {
    // The standard check value for CRC-32.
    EXPECT_EQ(crc32("123456789"), 0xCBF43926u);
    EXPECT_EQ(crc32(""), 0u);
}
