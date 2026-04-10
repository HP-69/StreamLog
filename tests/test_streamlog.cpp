#include <gtest/gtest.h>

#include <fcntl.h>
#include <filesystem>
#include <string>
#include <unistd.h>

#include "streamlog/bytes.hpp"
#include "streamlog/crc32.hpp"
#include "streamlog/file.hpp"
#include "streamlog/record.hpp"
#include "streamlog/segment.hpp"

using namespace streamlog;
namespace fs = std::filesystem;

namespace {

// Gives each test its own empty directory and removes it afterwards.
class TempDirTest : public ::testing::Test {
protected:
    void SetUp() override {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        dir_ = fs::temp_directory_path() /
               ("streamlog_" + std::to_string(::getpid()) + "_" + info->name());
        fs::remove_all(dir_);
        fs::create_directories(dir_);
    }
    void TearDown() override { fs::remove_all(dir_); }

    fs::path dir_;
};

}  // namespace

// --- Checksums ---------------------------------------------------------------

TEST(Crc32, MatchesKnownVector) {
    // The standard check value for CRC-32.
    EXPECT_EQ(crc32("123456789"), 0xCBF43926u);
    EXPECT_EQ(crc32(""), 0u);
}

TEST(Crc32, CanBeComputedInPieces) {
    EXPECT_EQ(crc32("56789", crc32("1234")), crc32("123456789"));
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

// --- File helpers ------------------------------------------------------------

using FileTest = TempDirTest;

TEST_F(FileTest, ReadStopsAtEndOfFile) {
    UniqueFd fd = open_file(dir_ / "file", O_RDWR | O_CREAT);
    write_at(fd.get(), "hello world", 0);
    EXPECT_EQ(read_at(fd.get(), 5, 6), "world");
    EXPECT_EQ(read_at(fd.get(), 100, 6), "world");
    EXPECT_EQ(read_at(fd.get(), 100, 50), "");
}

TEST_F(FileTest, AtomicWriteReplacesContentAndLeavesNoTempFile) {
    const fs::path path = dir_ / "state";
    write_file_atomically(path, "a longer first version");
    write_file_atomically(path, "second");

    EXPECT_EQ(read_at(open_file(path, O_RDONLY).get(), 100, 0), "second");
    EXPECT_FALSE(fs::exists(dir_ / "state.tmp"));
}

TEST_F(FileTest, OpeningMissingFileThrows) {
    EXPECT_THROW(open_file(dir_ / "missing", O_RDONLY), std::system_error);
}

// --- Record format -----------------------------------------------------------

using RecordTest = TempDirTest;

TEST_F(RecordTest, HeaderLayoutMatchesTheSpec) {
    const std::string bytes = encode_record({.offset = 5, .timestamp_ms = 9, .payload = "abc"});
    ASSERT_EQ(bytes.size(), 24u + 3u);

    ByteReader reader(bytes);
    EXPECT_EQ(reader.get<std::uint64_t>(), 5u);  // offset
    EXPECT_EQ(reader.get<std::uint32_t>(), 3u);  // length
    EXPECT_EQ(reader.get<std::uint64_t>(), 9u);  // timestamp_ms
    reader.get<std::uint32_t>();                 // checksum
    EXPECT_EQ(reader.get_raw(3), "abc");
}

TEST_F(RecordTest, ReaderReturnsRecordsInOrder) {
    // The middle payload is bigger than the reader's chunk size.
    const std::string big(200'000, 'x');
    const std::string bytes = encode_record({0, 1, "first"}) + encode_record({1, 2, big}) +
                              encode_record({2, 3, ""});
    UniqueFd fd = open_file(dir_ / "log", O_RDWR | O_CREAT);
    write_at(fd.get(), bytes, 0);

    RecordReader reader(fd.get(), 0, bytes.size());
    EXPECT_EQ(reader.next()->payload, "first");
    EXPECT_EQ(reader.next()->payload, big);
    EXPECT_EQ(reader.next()->payload, "");
    EXPECT_FALSE(reader.next().has_value());
    EXPECT_EQ(reader.position(), bytes.size());
}

TEST_F(RecordTest, AnyFlippedByteIsDetected) {
    const std::string good = encode_record({7, 1234, "payload"});
    UniqueFd fd = open_file(dir_ / "log", O_RDWR | O_CREAT);
    for (std::size_t i = 0; i < good.size(); ++i) {
        std::string bad = good;
        bad[i] ^= 0x01;
        write_at(fd.get(), bad, 0);
        EXPECT_FALSE(RecordReader(fd.get(), 0, bad.size()).next().has_value()) << "byte " << i;
    }
}

// --- Segments ----------------------------------------------------------------

using SegmentTest = TempDirTest;

TEST_F(SegmentTest, FileIsNamedAfterItsBaseOffset) {
    Segment segment(dir_, 42);
    EXPECT_TRUE(fs::exists(dir_ / "00000000000000000042.log"));
    EXPECT_EQ(segment.next_offset(), 42u);
}

TEST_F(SegmentTest, FindsEveryOffsetThroughTheSparseIndex) {
    Segment segment(dir_, 1000);
    for (std::uint64_t i = 1000; i < 1350; ++i) {
        segment.append({i, 0, "message-" + std::to_string(i)});
    }
    for (std::uint64_t i = 1000; i < 1350; ++i) {
        const auto record = segment.reader_at(i).next();
        ASSERT_TRUE(record.has_value());
        EXPECT_EQ(record->offset, i);
        EXPECT_EQ(record->payload, "message-" + std::to_string(i));
    }
}

TEST_F(SegmentTest, RecoverRebuildsStateFromTheFile) {
    {
        Segment segment(dir_, 0);
        for (std::uint64_t i = 0; i < 250; ++i) segment.append({i, 0, std::to_string(i)});
    }
    Segment reopened(dir_, 0);
    EXPECT_EQ(reopened.recover(), 0u);
    EXPECT_EQ(reopened.next_offset(), 250u);
    EXPECT_EQ(reopened.reader_at(249).next()->payload, "249");
}
