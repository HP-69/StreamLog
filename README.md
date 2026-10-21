<div align="center">

# StreamLog

**A small, persistent event streaming broker in C++23. The core ideas of Kafka on a single node.**

![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)
![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4)
![Tests](https://img.shields.io/badge/tests-GoogleTest-4285F4)
[![CI](https://github.com/HP-69/StreamLog/actions/workflows/ci.yml/badge.svg)](https://github.com/HP-69/StreamLog/actions/workflows/ci.yml)
![Runtime dependencies](https://img.shields.io/badge/runtime%20dependencies-none-2ea44f)

[Quick start](#quick-start) · [Architecture](#architecture) · [Storage](#storage) · [Protocol](#protocol) · [Benchmarks](#benchmarks)

</div>

---

Producers append messages to a **topic**. The broker stores them in order on disk, and any number of
consumers read them back at their own pace. A message is not deleted when it is read: each consumer
group just remembers its position, called an **offset**.

StreamLog is plain C++ on top of the operating system: files, sockets and threads, with no libraries to
install. It is built for **Windows** and also runs on Linux and macOS.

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

**1. Install a C++ compiler** (skip this if `g++ --version` already shows 13 or newer), then open a new
terminal:

```bat
winget install BrechtSanders.WinLibs.POSIX.UCRT
```

**2. Build** from the project folder:

```bat
.\build.bat
```

**3. Start the broker.** Stop it with <kbd>Ctrl</kbd>+<kbd>C</kbd>.

```bat
.\build\streamlog-server
```

Then, in another terminal:

```console
> .\build\streamlog-cli create orders 2
created orders

> .\build\streamlog-cli produce orders 0 "order created" "order paid"
offset 0
offset 1

> .\build\streamlog-cli consume orders 0 --from 0
0	order created
1	order paid
```

With a consumer group, reading resumes where the group stopped:

```console
> .\build\streamlog-cli consume orders 0 --group billing --max 1
0	order created

> .\build\streamlog-cli consume orders 0 --group billing
1	order paid
```

| Command | What it does |
|---|---|
| `.\build.bat` | Build the server, the CLI and the benchmark |
| `.\build.bat test` | Build and run the unit tests |
| `.\build.bat bench` | Build and run the benchmark |
| `.\build.bat clean` | Delete all build output |

On Linux and macOS, use `make`, `make test`, `make bench` and `make clean`.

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
                [--local]   start a temporary broker instead of connecting to one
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
        SE["<b>Segment</b><br/>sparse index + open file"]
        O["<b>OffsetStore</b><br/>group, topic, partition → offset"]
        F["<b>Flusher thread</b><br/>every second"]

        S --> B --> PA --> SE
        B --> O
        F -.->|sync to disk| PA
        F -.->|snapshot| O
    end

    SE --> L[("data/orders/0/*.log")]
    O --> D[("data/offsets.dat")]
```

Each layer only knows the one below it. `Broker` has no networking code, so most tests use it directly
without opening a socket. All operating system calls are inside `File` and `Socket`.

```text
include/streamlog/      src/ has the matching .cpp files
├── bytes.hpp           big-endian encoding and bounds-checked decoding
├── crc32.hpp           checksum
├── file.hpp            files        (file_windows.cpp, file_posix.cpp)
├── socket.hpp          TCP sockets  (Winsock or BSD sockets)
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
- **Older segments:** these were synced to disk before the next one was created, so damage there is not a
  torn write. The broker refuses to start instead of silently dropping data.

### What survives a failure?

A `PRODUCE` is acknowledged once the data is in the operating system's page cache. A background thread
forces it to disk every second (`FlushFileBuffers` on Windows, `fsync` elsewhere).

| Failure | Acknowledged messages |
|---|---|
| The broker crashes or is killed | Safe, because the page cache belongs to the operating system |
| Power loss or system crash | Can lose up to roughly the last flush interval (1 s by default) |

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
because every read passes its own file position instead of moving one shared by all threads.

**A turnstile against starvation.** `std::shared_mutex` does not promise fairness. On Linux, busy readers
could lock a writer out almost completely: one concurrency test took 117 seconds instead of a fraction of
a second. Now everyone passes a small mutex first. A waiting writer holds it, so new readers queue behind.

**Syncing under the shared lock.** Consumers that are already reading can continue during a slow disk
sync. Producers to that partition wait for it.

**Atomic replace for offsets.** `offsets.dat` is written to a temporary file, synced and then renamed.
After a crash the file is either the old version or the new one, never half of each.

**Clean shutdown.** Ctrl+C only sets a flag, since very little is safe inside a signal handler. The server
then stops accepting, shuts down each socket to wake the thread blocked on it, and joins every thread
before the final flush.

**At-least-once delivery.** The CLI commits after it has printed a batch. If it crashes in between, those
messages are read again but none are skipped.

**One broker per data directory.** An exclusively opened lock file prevents two processes from appending to
the same files. The operating system releases it even if the broker crashes.

## Benchmarks

```bat
.\build.bat bench
.\build\streamlog-bench --local --size 1024
```

`--local` starts a temporary broker inside the benchmark. Leave it out to test one that is already running.

Results on Windows, 100,000 messages of 100 bytes:

| | Machine A | Machine B |
|---|---:|---:|
| **Produce throughput** | **32,480 msgs/sec** | **13,341 msgs/sec** |
| Average latency | 30.8 µs | 74.9 µs |
| p50 latency | 28.9 µs | 75.6 µs |
| **p99 latency** | **49.5 µs** | **124.0 µs** |
| Consume throughput | 1,300,979 msgs/sec | 769,112 msgs/sec |

<sub>Two GitHub Actions `windows-latest` virtual machines, g++ 15.2. Median of 4 runs each, every metric on
its own. The same code ran on both, so the gap comes from the shared cloud hardware. A normal PC will give
different numbers.</sub>

How to read these numbers:

- One producer sends one message at a time and waits for each reply, so produce throughput is limited by
  the round trip and not by the disk.
- Client and broker run on the same machine, so there is no real network latency.
- Latency is measured up to the acknowledgement, which does not wait for the data to reach the disk.
- Consuming is much faster because one fetch returns up to 1,000 messages, here straight from the page
  cache.

## Tests

The 38 tests cover append and fetch, segment rolling, index rebuild, offset persistence, and the server over
real sockets. The recovery test cuts the last record at every possible byte.

```bat
.\build.bat test
```

Every push is tested on Windows and Linux. On Linux and macOS the tests can also run with a sanitizer, for
example `make test SANITIZE=thread`.

## Limitations

These are left out on purpose to keep the project small:

- no replication, so a lost disk means lost data
- no retention or compaction; logs grow until you delete them
- the producer picks the partition, and consumer groups do not divide partitions among members
- no authentication or encryption, so the server listens on `127.0.0.1` by default
- one thread per client suits hundreds of connections, not tens of thousands
