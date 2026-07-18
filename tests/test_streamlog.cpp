#include <gtest/gtest.h>

#include <chrono>
#include <fcntl.h>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#include "streamlog/broker.hpp"
#include "streamlog/bytes.hpp"
#include "streamlog/client.hpp"
#include "streamlog/crc32.hpp"
#include "streamlog/file.hpp"
#include "streamlog/offset_store.hpp"
#include "streamlog/partition.hpp"
#include "streamlog/record.hpp"
#include "streamlog/segment.hpp"
#include "streamlog/server.hpp"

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

constexpr std::uint64_t kSegmentBytes = 10 * 1024 * 1024;
constexpr std::size_t kNoLimit = 100 * 1024 * 1024;

// Runs `action` and returns the status of the BrokerError it throws.
template <typename Action>
Status status_of(Action action) {
    try {
        action();
    } catch (const BrokerError& error) {
        return error.status();
    }
    return Status::Ok;
}

void append_numbered(Partition& partition, int count) {
    for (int i = 0; i < count; ++i) partition.append("message-" + std::to_string(i));
}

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

// --- Partition: append and fetch ---------------------------------------------

using PartitionTest = TempDirTest;

TEST_F(PartitionTest, AppendAssignsSequentialOffsets) {
    Partition partition(dir_, kSegmentBytes);
    EXPECT_EQ(partition.append("a"), 0u);
    EXPECT_EQ(partition.append("b"), 1u);
    EXPECT_EQ(partition.append("c"), 2u);
    EXPECT_EQ(partition.end_offset(), 3u);
}

TEST_F(PartitionTest, FetchReturnsRecordsFromTheRequestedOffset) {
    Partition partition(dir_, kSegmentBytes);
    append_numbered(partition, 10);

    const FetchResult result = partition.fetch(4, 3, kNoLimit);
    ASSERT_EQ(result.records.size(), 3u);
    EXPECT_EQ(result.records[0].offset, 4u);
    EXPECT_EQ(result.records[0].payload, "message-4");
    EXPECT_GT(result.records[0].timestamp_ms, 0u);
    EXPECT_EQ(result.records[2].payload, "message-6");
    EXPECT_EQ(result.end_offset, 10u);
}

TEST_F(PartitionTest, FetchAtTheEndIsEmptyAndPastTheEndThrows) {
    Partition partition(dir_, kSegmentBytes);
    append_numbered(partition, 3);
    EXPECT_TRUE(partition.fetch(3, 10, kNoLimit).records.empty());
    EXPECT_THROW(partition.fetch(4, 10, kNoLimit), std::out_of_range);
}

TEST_F(PartitionTest, FetchRespectsMaxBytesButAlwaysMakesProgress) {
    Partition partition(dir_, kSegmentBytes);
    for (int i = 0; i < 5; ++i) partition.append(std::string(1000, 'x'));
    EXPECT_EQ(partition.fetch(0, 100, 2500).records.size(), 2u);
    EXPECT_EQ(partition.fetch(0, 100, 10).records.size(), 1u);
}

TEST_F(PartitionTest, RejectsOversizedPayload) {
    Partition partition(dir_, kSegmentBytes);
    EXPECT_THROW(partition.append(std::string(kMaxPayloadSize + 1, 'x')), std::length_error);
    EXPECT_EQ(partition.end_offset(), 0u);
}

// --- Partition: segment rolling ----------------------------------------------

TEST_F(PartitionTest, RollsSegmentsAndFetchesAcrossThem) {
    Partition partition(dir_, 1024);
    append_numbered(partition, 200);
    EXPECT_GT(partition.segment_count(), 3u);
    for (const auto& entry : fs::directory_iterator(dir_)) {
        EXPECT_LE(fs::file_size(entry), 1024u);
    }

    const FetchResult result = partition.fetch(0, 1000, kNoLimit);
    ASSERT_EQ(result.records.size(), 200u);
    for (std::size_t i = 0; i < 200; ++i) {
        EXPECT_EQ(result.records[i].offset, i);
        EXPECT_EQ(result.records[i].payload, "message-" + std::to_string(i));
    }
}

// --- Partition: startup and crash recovery -----------------------------------

TEST_F(PartitionTest, RestartRebuildsIndexAcrossSegments) {
    std::size_t segments = 0;
    {
        Partition partition(dir_, 8192);
        append_numbered(partition, 1000);
        segments = partition.segment_count();
        ASSERT_GT(segments, 1u);
    }
    Partition reopened(dir_, 8192);
    EXPECT_EQ(reopened.segment_count(), segments);
    EXPECT_EQ(reopened.end_offset(), 1000u);
    for (std::uint64_t offset : {0, 99, 100, 101, 555, 999}) {
        EXPECT_EQ(reopened.fetch(offset, 1, kNoLimit).records.at(0).payload,
                  "message-" + std::to_string(offset));
    }
    EXPECT_EQ(reopened.append("next"), 1000u);
}

TEST_F(PartitionTest, TornWriteIsRemovedAtEveryPossibleCutPoint) {
    const fs::path log = dir_ / Segment::file_name(0);
    const std::size_t last_record = kRecordHeaderSize + std::string("message-2").size();

    // Cut the last record short by 1 byte, 2 bytes, ... all but 1 byte.
    for (std::size_t cut = 1; cut < last_record; ++cut) {
        fs::remove(log);
        {
            Partition partition(dir_, kSegmentBytes);
            append_numbered(partition, 3);
        }
        const auto full_size = fs::file_size(log);
        fs::resize_file(log, full_size - cut);

        Partition recovered(dir_, kSegmentBytes);
        EXPECT_EQ(recovered.end_offset(), 2u) << "cut " << cut;
        EXPECT_EQ(fs::file_size(log), full_size - last_record);
        EXPECT_EQ(recovered.append("replacement"), 2u);
        EXPECT_EQ(recovered.fetch(0, 10, kNoLimit).records.at(2).payload, "replacement");
    }
}

TEST_F(PartitionTest, BadChecksumAtTheTailIsRemoved) {
    const fs::path log = dir_ / Segment::file_name(0);
    {
        Partition partition(dir_, kSegmentBytes);
        append_numbered(partition, 3);
    }
    write_at(open_file(log, O_RDWR).get(), "X", fs::file_size(log) - 1);

    Partition recovered(dir_, kSegmentBytes);
    EXPECT_EQ(recovered.end_offset(), 2u);
}

TEST_F(PartitionTest, RefusesToOpenWhenAnOlderSegmentIsCorrupt) {
    {
        Partition partition(dir_, 1024);
        append_numbered(partition, 200);
    }
    write_at(open_file(dir_ / Segment::file_name(0), O_RDWR).get(), "X", 30);
    EXPECT_THROW(Partition(dir_, 1024), std::runtime_error);
}

// --- Partition: concurrency --------------------------------------------------

TEST_F(PartitionTest, ConcurrentAppendsAndFetchesStayConsistent) {
    constexpr int kWriters = 4;
    constexpr int kPerWriter = 1000;
    constexpr std::uint64_t kTotal = kWriters * kPerWriter;
    Partition partition(dir_, 16 * 1024);  // small, so rolling happens as well

    std::vector<std::thread> threads;
    for (int w = 0; w < kWriters; ++w) {
        threads.emplace_back([&] { append_numbered(partition, kPerWriter); });
    }
    for (int r = 0; r < 4; ++r) {
        threads.emplace_back([&] {
            std::uint64_t next = 0;
            while (next < kTotal) {
                for (const Record& record : partition.fetch(next, 100, kNoLimit).records) {
                    ASSERT_EQ(record.offset, next++);
                }
            }
        });
    }
    threads.emplace_back([&] {
        while (partition.end_offset() < kTotal) partition.sync();
    });
    for (auto& thread : threads) thread.join();

    EXPECT_EQ(partition.end_offset(), kTotal);
}

// --- Consumer offsets --------------------------------------------------------

using OffsetStoreTest = TempDirTest;

TEST_F(OffsetStoreTest, TracksEachGroupTopicAndPartitionSeparately) {
    OffsetStore store(dir_ / "offsets.dat");
    store.commit({"billing", "orders", 0}, 10);
    store.commit({"billing", "orders", 1}, 20);
    store.commit({"audit", "orders", 0}, 30);
    store.commit({"billing", "orders", 0}, 11);

    EXPECT_EQ(store.committed({"billing", "orders", 0}), 11u);
    EXPECT_EQ(store.committed({"billing", "orders", 1}), 20u);
    EXPECT_EQ(store.committed({"audit", "orders", 0}), 30u);
    EXPECT_EQ(store.committed({"audit", "orders", 1}), std::nullopt);
}

TEST_F(OffsetStoreTest, FlushedOffsetsSurviveRestart) {
    {
        OffsetStore store(dir_ / "offsets.dat");
        store.commit({"billing", "orders", 0}, 42);
        store.flush();
        store.commit({"billing", "orders", 0}, 99);  // never flushed
    }
    OffsetStore reopened(dir_ / "offsets.dat");
    EXPECT_EQ(reopened.committed({"billing", "orders", 0}), 42u);
}

TEST_F(OffsetStoreTest, CorruptFileIsRejected) {
    write_file_atomically(dir_ / "offsets.dat", "definitely not offsets");
    EXPECT_THROW(OffsetStore(dir_ / "offsets.dat"), std::runtime_error);
}

// --- Broker ------------------------------------------------------------------

using BrokerTest = TempDirTest;

TEST_F(BrokerTest, StoresPartitionsInSeparateDirectories) {
    Broker broker({.data_dir = dir_});
    broker.create_topic("orders", 3);
    EXPECT_TRUE(fs::is_directory(dir_ / "orders" / "0"));
    EXPECT_TRUE(fs::is_directory(dir_ / "orders" / "2"));

    EXPECT_EQ(broker.produce("orders", 0, "a"), 0u);
    EXPECT_EQ(broker.produce("orders", 1, "b"), 0u);  // offsets are per partition
    EXPECT_EQ(broker.fetch("orders", 1, 0, 10).records.at(0).payload, "b");
}

TEST_F(BrokerTest, ReportsCallerMistakes) {
    Broker broker({.data_dir = dir_});
    broker.create_topic("orders", 1);

    EXPECT_EQ(status_of([&] { broker.create_topic("orders", 1); }), Status::TopicExists);
    EXPECT_EQ(status_of([&] { broker.create_topic("empty", 0); }), Status::BadRequest);
    for (const char* name : {"", "../escape", "a/b", ".hidden", "offsets.dat"}) {
        EXPECT_EQ(status_of([&] { broker.create_topic(name, 1); }), Status::BadRequest) << name;
    }
    EXPECT_EQ(status_of([&] { broker.produce("missing", 0, "x"); }), Status::UnknownTopic);
    EXPECT_EQ(status_of([&] { broker.produce("orders", 1, "x"); }), Status::UnknownTopic);
    EXPECT_EQ(status_of([&] { broker.fetch("orders", 0, 1, 1); }), Status::OffsetOutOfRange);
    EXPECT_EQ(status_of([&] { broker.commit_offset({"g", "orders", 0}, 1); }),
              Status::OffsetOutOfRange);
}

TEST_F(BrokerTest, TopicsAndOffsetsSurviveRestart) {
    {
        Broker broker({.data_dir = dir_});
        broker.create_topic("orders", 2);
        broker.produce("orders", 1, "first");
        broker.produce("orders", 1, "second");
        broker.commit_offset({"billing", "orders", 1}, 1);
    }
    Broker broker({.data_dir = dir_});
    const std::uint64_t next = broker.committed_offset({"billing", "orders", 1}).value();
    EXPECT_EQ(broker.fetch("orders", 1, next, 10).records.at(0).payload, "second");
    EXPECT_EQ(broker.produce("orders", 1, "third"), 2u);
}

TEST_F(BrokerTest, OffsetsAreFlushedPeriodically) {
    Broker broker({.data_dir = dir_, .flush_interval = std::chrono::milliseconds(10)});
    broker.create_topic("orders", 1);
    broker.commit_offset({"billing", "orders", 0}, 0);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!fs::exists(dir_ / "offsets.dat") && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT_TRUE(fs::exists(dir_ / "offsets.dat"));
}

TEST_F(BrokerTest, DataDirectoryCannotBeSharedByTwoBrokers) {
    Broker broker({.data_dir = dir_});
    EXPECT_THROW(Broker({.data_dir = dir_}), std::runtime_error);
}

// --- Server and client over real sockets -------------------------------------

class ServerTest : public TempDirTest {
protected:
    void SetUp() override {
        TempDirTest::SetUp();
        broker_.emplace(BrokerConfig{.data_dir = dir_});
        server_.emplace(*broker_, "127.0.0.1", 0);
    }
    void TearDown() override {
        server_.reset();
        broker_.reset();
        TempDirTest::TearDown();
    }
    Client connect() { return Client("127.0.0.1", server_->port()); }

    std::optional<Broker> broker_;
    std::optional<Server> server_;
};

TEST_F(ServerTest, AllOperationsWorkOverTcp) {
    Client client = connect();
    client.create_topic("orders", 2);
    EXPECT_EQ(client.produce("orders", 1, "first"), 0u);
    EXPECT_EQ(client.produce("orders", 1, std::string("bin\0ary", 7)), 1u);

    const FetchResult result = client.fetch("orders", 1, 0, 10);
    ASSERT_EQ(result.records.size(), 2u);
    EXPECT_EQ(result.records[1].payload, std::string("bin\0ary", 7));
    EXPECT_EQ(result.end_offset, 2u);

    const OffsetKey key{"billing", "orders", 1};
    EXPECT_EQ(client.committed_offset(key), std::nullopt);
    client.commit_offset(key, 2);
    EXPECT_EQ(client.committed_offset(key), 2u);
}

TEST_F(ServerTest, ErrorsKeepTheConnectionUsable) {
    Client client = connect();
    EXPECT_EQ(status_of([&] { client.produce("missing", 0, "x"); }), Status::UnknownTopic);
    client.create_topic("orders", 1);
    EXPECT_EQ(status_of([&] { client.create_topic("orders", 1); }), Status::TopicExists);
    EXPECT_EQ(status_of([&] { client.fetch("orders", 0, 5, 1); }), Status::OffsetOutOfRange);
    EXPECT_EQ(client.produce("orders", 0, "still works"), 0u);
}

TEST_F(ServerTest, LargestPayloadRoundTrips) {
    Client client = connect();
    client.create_topic("orders", 1);
    const std::string payload(kMaxPayloadSize, 'x');
    client.produce("orders", 0, payload);
    EXPECT_EQ(client.fetch("orders", 0, 0, 10).records.at(0).payload, payload);
}

TEST_F(ServerTest, ServesManyClientsAtOnce) {
    connect().create_topic("orders", 2);
    std::vector<std::thread> threads;
    for (std::uint32_t i = 0; i < 8; ++i) {
        threads.emplace_back([&, i] {
            Client client = connect();
            for (int n = 0; n < 200; ++n) client.produce("orders", i % 2, "x");
        });
    }
    for (auto& thread : threads) thread.join();
    EXPECT_EQ(broker_->fetch("orders", 0, 0, 1).end_offset, 800u);
    EXPECT_EQ(broker_->fetch("orders", 1, 0, 1).end_offset, 800u);
}

TEST_F(ServerTest, ShutdownDisconnectsIdleClients) {
    Client client = connect();
    client.create_topic("orders", 1);
    server_.reset();  // would hang here if a client thread stayed blocked
    EXPECT_THROW(client.produce("orders", 0, "x"), std::exception);
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
