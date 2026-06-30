<div align="center">

# StreamLog

**A small, persistent event streaming broker in C++23. The core ideas of Kafka on a single node.**

![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)
![CMake](https://img.shields.io/badge/CMake-3.20%2B-064F8C?logo=cmake&logoColor=white)
![Tests](https://img.shields.io/badge/tests-GoogleTest-4285F4)
![Runtime dependencies](https://img.shields.io/badge/runtime%20dependencies-none-2ea44f)

[Quick start](#quick-start) · [Architecture](#architecture) · [Storage](#storage) · [Protocol](#protocol) · [Benchmarks](#benchmarks)

</div>

---

Producers append messages to a **topic**. The broker stores them in order on disk, and any number of
consumers read them back at their own pace. A message is not deleted when it is read: each consumer
group just remembers its position, called an **offset**.

StreamLog is built directly on POSIX files, sockets and threads.

| Feature | How it works |
|---|---|
| **Topics and partitions** | Each partition is an independent, ordered log in its own directory |
| **Segmented storage** | Append-only files that roll over at 10 MB |
| **Fast lookups** | Sparse in-memory index, rebuilt on startup |
| **Crash recovery** | Every record has a CRC-32; a torn write at the tail is cut off |
| **Consumer groups** | Committed offsets are saved with an atomic file replace |
| **Concurrency** | Parallel readers and serialized writers per partition |
| **Networking** | Length-prefixed binary protocol over TCP, one thread per client |

## Quick start

You need CMake 3.20+ and a C++23 compiler. GoogleTest is downloaded during configuration.

```bash
cmake -B build
cmake --build build -j
ctest --test-dir build
```

Start the broker:

```bash
./build/streamlog-server
```

Then, in another terminal:

```console
$ ./build/streamlog-cli create orders 2
created orders

$ ./build/streamlog-cli produce orders 0 "order created" "order paid"
offset 0
offset 1

$ ./build/streamlog-cli consume orders 0 --from 0
0	order created
1	order paid
```

With a consumer group, reading resumes where the group stopped:

```console
$ ./build/streamlog-cli consume orders 0 --group billing --max 1
0	order created

$ ./build/streamlog-cli consume orders 0 --group billing
1	order paid
```

<details>
<summary><b>All commands and options</b></summary>

```text
streamlog-server [--host 127.0.0.1] [--port 9092] [--data-dir ./data]
                 [--max-segment-bytes 10485760] [--flush-interval-ms 1000]

streamlog-cli [--host 127.0.0.1] [--port 9092] <command>
  create  <topic> <partitions>
  produce <topic> <partition> [message...]   without a message: one per stdin line
  consume <topic> <partition> [options]
      --from <offset>   start here (default: committed offset, or 0)
      --group <name>    resume from this group's offset and commit progress
      --max <count>     stop after this many messages
      --follow          keep waiting for new messages

streamlog-bench [--host 127.0.0.1] [--port 9092] [--messages 100000] [--size 100]
```

</details>

## Architecture

```mermaid
flowchart TB
    P([Producer]) & C([Consumer]) -->|TCP frames| S

    subgraph broker [StreamLog process]
        S["<b>Server</b><br/>accept thread + one thread per client"]
        B["<b>Broker</b><br/>topic name → partitions"]
        PA["<b>Partition</b><br/>std::shared_mutex"]
        SE["<b>Segment</b><br/>sparse index + file descriptor"]
        O["<b>OffsetStore</b><br/>group, topic, partition → offset"]
        F["<b>Flusher thread</b><br/>every second"]

        S --> B --> PA --> SE
        B --> O
        F -.->|fsync| PA
        F -.->|snapshot| O
    end

    SE --> L[("data/orders/0/*.log")]
    O --> D[("data/offsets.dat")]
```

Each layer only knows the one below it. `Broker` has no networking code, so most tests use it directly
without opening a socket.

```text
include/streamlog/      src/ has the matching .cpp files
├── bytes.hpp           big-endian encoding and bounds-checked decoding
├── crc32.hpp           checksum
├── file.hpp            RAII file descriptor, pread/pwrite/fsync helpers
├── record.hpp          record format and buffered reader
├── segment.hpp         one log file and its index
├── partition.hpp       rolling, locking, startup recovery
├── offset_store.hpp    consumer group offsets
├── broker.hpp          topics and background flushing
├── protocol.hpp        TCP framing
├── server.hpp          connections and request handling
└── client.hpp          client library used by the CLI and the benchmark
```

## Storage

```text
data/
├── offsets.dat
└── orders/
    ├── 0/
    │   ├── 00000000000000000000.log     offsets 0 to 78,250
    │   └── 00000000000000078251.log     active segment, starts at offset 78,251
    └── 1/
        └── 00000000000000000000.log
```

### Record format

```text
┌───────────┬───────────┬───────────────┬─────────────┬───────────────┐
│ offset 8B │ length 4B │ timestamp 8B  │ checksum 4B │ payload  N B  │
└───────────┴───────────┴───────────────┴─────────────┴───────────────┘
```

All integers are big-endian. The checksum covers the header fields as well as the payload, so a damaged
length or offset is detected too.

### Finding a message

The index holds the file position of every 100th record. To read offset 250, the broker:

1. binary-searches the segments for the file that contains it,
2. binary-searches that segment's index and finds the entry for offset 200,
3. scans forward 50 records from there.

A full index would make step 3 unnecessary, but it would need 100 times the memory.

### Crash recovery

On startup every record is read and verified, which also rebuilds the index.

- **Active segment:** the file is truncated at the first invalid record. This removes a write that was
  cut off by a crash.
- **Older segments:** these were `fsync`ed before the next one was created, so damage there is not a
  torn write. The broker refuses to start instead of silently dropping data.

### What survives a failure?

A `PRODUCE` is acknowledged once the data is in the operating system's page cache. A background thread
calls `fsync` every second.

| Failure | Acknowledged messages |
|---|---|
| The broker crashes or is killed (`kill -9`) | Safe, because the page cache belongs to the kernel |
| Power loss or kernel panic | Can lose up to roughly the last flush interval (1 s by default) |

> On macOS, `fsync` hands data to the drive but does not force the drive to empty its own cache.

## Protocol

Requests and responses use the same frame. `length` counts everything after itself.

```text
┌───────────┬───────────────────────┬──────────────┐
│ length 4B │ opcode or status  1B  │ payload  N B │
└───────────┴───────────────────────┴──────────────┘
```

`str` is `[2B length][bytes]` and `blob` is `[4B length][bytes]`.

| Opcode | Request | Response |
|---|---|---|
| `1` CREATE_TOPIC | `str topic, u32 partitions` | empty |
| `2` PRODUCE | `str topic, u32 partition, blob message` | `u64 offset` |
| `3` FETCH | `str topic, u32 partition, u64 offset, u32 max_records` | `u64 end_offset, u32 count, count × (u64 offset, u64 timestamp_ms, blob message)` |
| `4` COMMIT_OFFSET | `str group, str topic, u32 partition, u64 offset` | empty |
| `5` FETCH_OFFSET | `str group, str topic, u32 partition` | `u8 found, u64 offset` |

| Status | Meaning |
|---|---|
| `0` | OK |
| `1` | Bad request |
| `2` | Unknown topic or partition |
| `3` | Topic already exists |
| `4` | Offset out of range |
| `5` | Internal error |

For any status other than `0`, the payload is an error message and the connection stays open. A message
can be up to 1 MiB, and one fetch returns about 1 MiB at most.

## Design notes

**Reader/writer lock per partition.** Appends take the `std::shared_mutex` exclusively, because assigning
an offset and writing the record must happen as one step. Fetches share it. They can run in parallel
because `pread` takes the position as an argument, while `read` would move a file position shared by all
threads.

**`fsync` under the shared lock.** Consumers keep reading during a slow `fsync`. Producers to that
partition wait for it.

**Atomic replace for offsets.** `offsets.dat` is written to a temporary file, synced and then renamed.
After a crash the file is either the old version or the new one, never half of each.

**Clean shutdown.** The signals are blocked in every thread, and `main` waits for them with `sigwait`. The
server then wakes its accept thread through a pipe, calls `shutdown()` on each socket to unblock `recv`,
and joins every thread before the final flush.

**At-least-once delivery.** The CLI commits after it has printed a batch. If it crashes in between, those
messages are read again but none are skipped.

**One broker per data directory.** An `flock` prevents two processes from appending to the same files. The
kernel releases it even if the broker crashes.

## Benchmarks

```bash
./build/streamlog-server
./build/streamlog-bench                # 100,000 messages of 100 bytes
./build/streamlog-bench --size 1024
```

| 100,000 messages | 100 B | 1 KiB |
|---|---:|---:|
| **Produce throughput** | **61,768 msgs/sec** | **46,723 msgs/sec** |
| Average latency | 16.2 µs | 21.4 µs |
| p50 latency | 15.8 µs | 21.1 µs |
| **p99 latency** | **23.0 µs** | **28.2 µs** |
| Consume throughput | 2,812,442 msgs/sec | 441,538 msgs/sec |

<sub>Apple M5, macOS 26.6, Apple clang 21, Release build. Median of 5 runs (100 B) and 3 runs (1 KiB), each
metric on its own.</sub>

How to read these numbers:

- One producer sends one message at a time and waits for each reply, so produce throughput is limited by
  the round trip and not by the disk.
- Client and broker run on the same machine, so there is no real network latency.
- Latency is measured up to the acknowledgement, which does not wait for `fsync`.
- Consuming is much faster because one fetch returns up to 1,000 messages, here straight from the page
  cache.

## Tests

The 38 tests cover append and fetch, segment rolling, index rebuild, offset persistence, and the server over
real sockets. The recovery test cuts the last record at every possible byte. To run them with a sanitizer:

```bash
cmake -B build-tsan -DSTREAMLOG_SANITIZE=thread        # or: address, undefined
cmake --build build-tsan -j
ctest --test-dir build-tsan
```

## Limitations

These are left out on purpose to keep the project small:

- no replication, so a lost disk means lost data
- no retention or compaction; logs grow until you delete them
- the producer picks the partition, and consumer groups do not divide partitions among members
- no authentication or encryption, so the server listens on `127.0.0.1` by default
- one thread per client suits hundreds of connections, not tens of thousands
