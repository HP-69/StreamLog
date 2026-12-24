#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "streamlog/broker.hpp"
#include "streamlog/bytes.hpp"
#include "streamlog/client.hpp"
#include "streamlog/crc32.hpp"
#include "streamlog/file.hpp"
#include "streamlog/log.hpp"
#include "streamlog/offset_store.hpp"
#include "streamlog/partition.hpp"
#include "streamlog/protocol.hpp"
#include "streamlog/record.hpp"
#include "streamlog/segment.hpp"
#include "streamlog/server.hpp"
#include "streamlog/server_config.hpp"
#include "streamlog/socket.hpp"

using namespace streamlog;
namespace fs = std::filesystem;

namespace {

// Gives each test its own empty directory and removes it afterwards.
class TempDirTest : public ::testing::Test {
protected:
    void SetUp() override {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        dir_ = fs::temp_directory_path() /
               ("streamlog_" + std::to_string(std::random_device{}()) + "_" + info->name());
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

TEST(Bytes, ExpectEndRejectsLeftoverData) {
    ByteReader reader("ab");
    reader.get<std::uint8_t>();
    EXPECT_THROW(reader.expect_end(), std::invalid_argument);
    reader.get<std::uint8_t>();
    EXPECT_NO_THROW(reader.expect_end());
}

// --- Server configuration ----------------------------------------------------

using ConfigTest = TempDirTest;

TEST_F(ConfigTest, ExampleFileMatchesTheBuiltInDefaults) {
    // Start from different values to prove that the file sets every option.
    ServerConfig config = parse_server_args(
        {"--host", "1.2.3.4", "--port", "1", "--data-dir", "x", "--max-segment-bytes", "1",
         "--flush-interval-ms", "1", "--log-level", "error"});
    config.load_file("config.example");  // tests run from the project directory

    const ServerConfig defaults;
    EXPECT_EQ(config.host, defaults.host);
    EXPECT_EQ(config.port, defaults.port);
    EXPECT_EQ(config.log_level, defaults.log_level);
    EXPECT_EQ(config.broker.data_dir, defaults.broker.data_dir);
    EXPECT_EQ(config.broker.max_segment_bytes, defaults.broker.max_segment_bytes);
    EXPECT_EQ(config.broker.flush_interval, defaults.broker.flush_interval);
}

TEST_F(ConfigTest, CommandLineWinsOverTheFile) {
    const fs::path path = dir_ / "streamlog.conf";
    write_file_atomically(path, "# comment\r\n\r\n  port = 1000 \r\nlog-level=debug\r\n");

    const ServerConfig config = parse_server_args({"--port", "2000", "--config", path.string()});
    EXPECT_EQ(config.port, 2000);
    EXPECT_EQ(config.log_level, LogLevel::Debug);
}

TEST_F(ConfigTest, MistakesAreRejected) {
    const std::vector<std::vector<std::string>> mistakes = {
        {"--port"},     {"--port", "65536"},      {"--port", "12abc"},
        {"port", "1"},  {"--unknown", "1"},       {"--flush-interval-ms", "0"},
        {"--host", ""}, {"--log-level", "loud"},
    };
    for (const auto& args : mistakes) {
        EXPECT_THROW(parse_server_args(args), std::invalid_argument) << args[0];
    }
    EXPECT_THROW(parse_server_args({"--config", (dir_ / "missing").string()}), std::runtime_error);
}

TEST_F(ConfigTest, FileErrorsNameTheLine) {
    const fs::path path = dir_ / "streamlog.conf";
    write_file_atomically(path, "port = 1000\nnonsense\n");
    try {
        parse_server_args({"--config", path.string()});
        FAIL() << "expected an exception";
    } catch (const std::invalid_argument& error) {
        EXPECT_NE(std::string(error.what()).find("streamlog.conf:2:"), std::string::npos)
            << error.what();
    }
}

// --- File helpers ------------------------------------------------------------

using FileTest = TempDirTest;

TEST_F(FileTest, ReadStopsAtEndOfFile) {
    File file(dir_ / "file", File::Mode::ReadWrite);
    file.write_at("hello world", 0);
    EXPECT_EQ(file.read_at(5, 6), "world");
    EXPECT_EQ(file.read_at(100, 6), "world");
    EXPECT_EQ(file.read_at(100, 50), "");
}

TEST_F(FileTest, AtomicWriteReplacesContentAndLeavesNoTempFile) {
    const fs::path path = dir_ / "state";
    write_file_atomically(path, "a longer first version");
    write_file_atomically(path, "second");

    EXPECT_EQ(File(path, File::Mode::Read).read_at(100, 0), "second");
    EXPECT_FALSE(fs::exists(dir_ / "state.tmp"));
}

TEST_F(FileTest, OpeningMissingFileThrows) {
    EXPECT_THROW(File(dir_ / "missing", File::Mode::Read), std::system_error);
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
    File file(dir_ / "log", File::Mode::ReadWrite);
    file.write_at(bytes, 0);

    RecordReader reader(file, 0, bytes.size());
    EXPECT_EQ(reader.next()->payload, "first");
    EXPECT_EQ(reader.next()->payload, big);
    EXPECT_EQ(reader.next()->payload, "");
    EXPECT_FALSE(reader.next().has_value());
    EXPECT_EQ(reader.position(), bytes.size());
}

TEST_F(RecordTest, AnyFlippedByteIsDetected) {
    const std::string good = encode_record({7, 1234, "payload"});
    File file(dir_ / "log", File::Mode::ReadWrite);
    for (std::size_t i = 0; i < good.size(); ++i) {
        std::string bad = good;
        bad[i] ^= 0x01;
        file.write_at(bad, 0);
        EXPECT_FALSE(RecordReader(file, 0, bad.size()).next().has_value()) << "byte " << i;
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
    for (std::uint64_t offset : {0u, 99u, 100u, 101u, 555u, 999u}) {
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
    File(log, File::Mode::ReadWrite).write_at("X", fs::file_size(log) - 1);

    Partition recovered(dir_, kSegmentBytes);
    EXPECT_EQ(recovered.end_offset(), 2u);
}

TEST_F(PartitionTest, RefusesToOpenWhenAnOlderSegmentIsCorrupt) {
    {
        Partition partition(dir_, 1024);
        append_numbered(partition, 200);
    }
    File(dir_ / Segment::file_name(0), File::Mode::ReadWrite).write_at("X", 30);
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
    for (const char* name : {"", "../escape", "a/b", ".hidden", "dot.", "offsets.dat"}) {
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

TEST_F(BrokerTest, CommittedOffsetsNeverPointPastRecoveredData) {
    {
        Broker broker({.data_dir = dir_});
        broker.create_topic("orders", 2);
        for (int i = 0; i < 3; ++i) broker.produce("orders", 0, "x");
        for (int i = 0; i < 3; ++i) broker.produce("orders", 1, "x");
        broker.commit_offset({"billing", "orders", 0}, 3);
        broker.commit_offset({"billing", "orders", 1}, 3);
    }
    // A power failure that lost the last record of partition 0 but not the commit.
    const fs::path log = dir_ / "orders" / "0" / Segment::file_name(0);
    fs::resize_file(log, fs::file_size(log) - 1);

    Broker broker({.data_dir = dir_});
    EXPECT_EQ(broker.committed_offset({"billing", "orders", 0}), 2u);
    EXPECT_EQ(broker.committed_offset({"billing", "orders", 1}), 3u);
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
    // For sending bytes that Client would never send.
    Socket connect_raw() { return Socket::connect("127.0.0.1", server_->port()); }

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

TEST_F(ServerTest, FramesMayArriveOneByteAtATime) {
    connect().create_topic("orders", 1);
    ByteWriter request;
    request.put_string("orders");
    request.put(std::uint32_t{0});
    request.put_blob("slow");
    ByteWriter frame;
    frame.put(static_cast<std::uint32_t>(1 + request.data().size()));
    frame.put(static_cast<std::uint8_t>(Opcode::Produce));
    frame.put_raw(request.data());

    Socket socket = connect_raw();
    for (char byte : frame.data()) socket.send_all({&byte, 1});
    EXPECT_EQ(receive_frame(socket).value().type, static_cast<std::uint8_t>(Status::Ok));
    EXPECT_EQ(connect().fetch("orders", 0, 0, 1).records.at(0).payload, "slow");
}

TEST_F(ServerTest, InvalidFrameLengthDropsOnlyThatClient) {
    Client healthy = connect();
    healthy.create_topic("orders", 1);
    for (std::uint32_t length : {std::uint32_t{0}, std::uint32_t{kMaxFrameSize + 1}, UINT32_MAX}) {
        ByteWriter prefix;
        prefix.put(length);
        Socket socket = connect_raw();
        socket.send_all(prefix.data());
        char byte;
        EXPECT_EQ(socket.receive_all(&byte, 1), 0u) << "length " << length;
    }
    EXPECT_EQ(healthy.produce("orders", 0, "x"), 0u);
}

TEST_F(ServerTest, MalformedRequestsAreRejectedWithoutSideEffects) {
    connect().create_topic("orders", 1);
    ByteWriter produce;
    produce.put_string("orders");
    produce.put(std::uint32_t{0});
    produce.put_blob("x");
    const std::string valid = produce.data();

    Socket socket = connect_raw();
    auto send = [&](std::uint8_t opcode, std::string_view payload) {
        send_frame(socket, opcode, payload);
        return static_cast<Status>(receive_frame(socket).value().type);
    };
    const auto opcode = static_cast<std::uint8_t>(Opcode::Produce);
    for (std::size_t size = 0; size < valid.size(); ++size) {
        EXPECT_EQ(send(opcode, valid.substr(0, size)), Status::BadRequest) << "size " << size;
    }
    EXPECT_EQ(send(opcode, valid + "!"), Status::BadRequest);
    EXPECT_EQ(send(99, ""), Status::BadRequest);
    EXPECT_EQ(broker_->fetch("orders", 0, 0, 1).end_offset, 0u);
    EXPECT_EQ(send(opcode, valid), Status::Ok);  // the connection still works
}

TEST_F(ServerTest, SurvivesClientsThatDisconnectAbruptly) {
    Client healthy = connect();
    healthy.create_topic("orders", 1);
    healthy.produce("orders", 0, std::string(kMaxPayloadSize, 'x'));

    ByteWriter fetch;
    fetch.put_string("orders");
    fetch.put(std::uint32_t{0});
    fetch.put(std::uint64_t{0});
    fetch.put(std::uint32_t{1});
    for (int i = 0; i < 20; ++i) {
        // One leaves in the middle of a request, one before reading its response.
        connect_raw().send_all(std::string_view("\0\0", 2));
        Socket socket = connect_raw();
        send_frame(socket, static_cast<std::uint8_t>(Opcode::Fetch), fetch.data());
    }
    EXPECT_EQ(healthy.produce("orders", 0, "still works"), 1u);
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
