<div align="center">

<a href="#architecture">
  <img src="docs/assets/hero-banner.svg" alt="StreamLog — Persistent Event Streaming Broker in C++23" width="100%" />
</a>

<br />

![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?style=for-the-badge&logo=cplusplus&logoColor=white)
![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4?style=for-the-badge&logo=windows&logoColor=white)
![Linux & macOS](https://img.shields.io/badge/POSIX-Linux%20%7C%20macOS-FCC624?style=for-the-badge&logo=linux&logoColor=black)
[![CI](https://github.com/HP-69/StreamLog/actions/workflows/ci.yml/badge.svg?style=for-the-badge)](https://github.com/HP-69/StreamLog/actions/workflows/ci.yml)
![Tests](https://img.shields.io/badge/GoogleTest-48%20tests-4285F4?style=for-the-badge&logo=google&logoColor=white)
![Dependencies](https://img.shields.io/badge/Runtime%20Deps-0-2ea44f?style=for-the-badge)

**The core architecture of Apache Kafka distilled into a single-node, zero-dependency C++23 broker.**

[Interactive Presentation](#interactive-dynamic-presentation) · [Quick Start](#quick-start) · [Architecture](#architecture) · [Dynamic Workflows](#dynamic-workflows) · [Storage & Formats](#storage--binary-formats) · [Wire Protocol](#wire-protocol) · [Concurrency](#concurrency--turnstile-design) · [Eraser Files](#editable-architecture-files-eraserio) · [Benchmarks](#benchmarks) · [Tests](#tests--ci)

</div>

> **Interactive Presentation:** Open [`docs/presentation/index.html`](docs/presentation/index.html) in any browser (zero build, works offline!) for a live, animated, glassmorphic 8-slide deck featuring real-time **Produce & Segment Rolling**, **At-Least-Once Consumer Groups**, **Sparse Index Lookup**, **Crash Recovery Fault Injection**, **Turnstile Concurrency Lab**, and a live **Big-Endian Binary & CRC-32 Inspector**.

---

## Interactive Dynamic Presentation

Open **[`docs/presentation/index.html`](docs/presentation/index.html)** directly in your browser — no server or build step needed.

| Slide | Interactive Effect / Simulator |
|---|---|
| **0. Overview** | Animated particle-network canvas, glowing live pipeline, animated KPI counters |
| **1. Architecture** | Click any of the 11 modules to spotlight dependencies, locks & source files |
| **2. Produce & Roll** | Send single events, bursts, or auto-stream; live IEEE 802.3 CRC-32; watch segment rolling & flusher |
| **3. Consumer Groups** | Dual independent cursors (`billing` / `analytics`); crash before `COMMIT_OFFSET` to watch replay |
| **4. Sparse Index** | Drag target offset slider to trace segment binary search → sparse jump → 64 KiB scan |
| **5. Crash Recovery** | Inject torn writes, bit flips, corrupt closed segments, or corrupt `offsets.dat` and restart |
| **6. Turnstile Lab** | Toggle *Without* vs *With* turnstile to watch Linux writer starvation vs fair queuing live |
| **7. Binary & CRC Lab** | Type any topic/partition/offset/payload to inspect color-coded big-endian hex bytes & CRC-32 live |

Keyboard shortcuts: `←` / `→` switch slides · `Space` auto-tour · `F` fullscreen.

---

## Table of Contents

- [Overview](#overview)
- [Quick Start](#quick-start)
- [CLI & Server Reference](#cli--server-reference)
- [Architecture](#architecture)
- [Dynamic Workflows](#dynamic-workflows)
  - [1. Atomic Topic Creation](#1-atomic-topic-creation)
  - [2. Produce & Segment Rolling](#2-produce--segment-rolling)
  - [3. Consume & Consumer Groups (At-Least-Once)](#3-consume--consumer-groups-at-least-once)
  - [4. Offset Lookup via Sparse Index](#4-offset-lookup-via-sparse-index)
  - [5. Background Flusher & Graceful Shutdown](#5-background-flusher--graceful-shutdown)
  - [6. Startup & Crash Recovery](#6-startup--crash-recovery)
- [Storage & Binary Formats](#storage--binary-formats)
- [Wire Protocol](#wire-protocol)
- [Concurrency & Turnstile Design](#concurrency--turnstile-design)
- [Cross-Platform OS Abstraction](#cross-platform-os-abstraction)
- [Durability & Failure Semantics](#durability--failure-semantics)
- [Repository Layout & Module Map](#repository-layout--module-map)
- [Limits, Constants & Validation Rules](#limits-constants--validation-rules)
- [Editable Architecture Files (Eraser.io)](#editable-architecture-files-eraserio)
- [Benchmarks](#benchmarks)
- [Tests & CI](#tests--ci)
- [Design Limitations](#design-limitations)

---

## Overview

Producers append immutable messages to a **topic** partition. StreamLog writes them sequentially to disk in append-only segment files and assigns each record a monotonically increasing **64-bit offset**. Messages are **not deleted when read** — any number of consumer groups can read the same stream independently, at their own pace, simply by tracking and committing their own offset.

StreamLog talks directly to the operating system using **plain C++23**, native files (`Win32` / `POSIX`), native TCP sockets (`Winsock2` / `BSD`), and `std::thread` — **zero external runtime libraries required**. It targets **Windows 10 and 11** as a first-class platform and also builds and passes CI on **Linux** (and builds on **macOS**).

| Capability | Implementation |
|---|---|
| **Topics & Partitions** | Up to `256` independent, ordered logs per topic, stored under `<data_dir>/<topic>/<partition>/` |
| **Atomic Topic Creation** | Directories staged in `.new-topic`, synced, then atomically renamed into place |
| **Segmented Storage** | Zero-padded 20-digit base-offset `.log` files that roll automatically at `10 MiB` |
| **Sparse In-Memory Index** | One `{offset, file_position}` entry every `100` records, rebuilt cleanly on restart |
| **Integrity & Recovery** | Continuous IEEE 802.3 CRC-32 over header + payload; torn writes truncated on active segment |
| **Consumer Groups** | Offsets keyed by `(group, topic, partition)` persisted via atomic `.tmp → sync → rename` |
| **Fair Concurrency** | Per-partition `std::shared_mutex` guarded by a **turnstile mutex** against Linux writer starvation |
| **Parallel Reads** | Lock-shared reads with explicit file offsets (`OVERLAPPED` on Windows, `pread` on POSIX) |
| **Binary TCP Protocol** | Big-endian length-prefixed frames (`[4B len][1B type][payload]`), `TCP_NODELAY`, thread-per-client |
| **Single-Broker Guard** | Exclusive `.lock` file (`share=0` / `flock`), auto-released by the OS even after a crash |
| **Clean Shutdown** | Signal flag (`SIGINT`/`SIGTERM`/`SIGBREAK`) → stop accept → `shutdown`/`CancelIoEx` → join → final flush |

---

## Quick Start

### Windows (Primary Target)

**1. Install MinGW-w64** (skip if `g++ --version` reports GCC 13 or newer), then open a new terminal:

```bat
winget install BrechtSanders.WinLibs.POSIX.UCRT
```

**2. Build** (`-static` bundles the C++ runtime directly into the `.exe` files):

```bat
.\build.bat
```

**3. Start the broker** (press <kbd>Ctrl</kbd>+<kbd>C</kbd> or <kbd>Ctrl</kbd>+<kbd>Break</kbd> to shut down cleanly):

```bat
.\build\streamlog-server
```

**4. Create a topic, produce, and consume** in a second terminal:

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

**5. Pipe lines from stdin or resume with a consumer group:**

```console
> echo order shipped | .\build\streamlog-cli produce orders 0
offset 2

> .\build\streamlog-cli consume orders 0 --group billing --max 1
0	order created

> .\build\streamlog-cli consume orders 0 --group billing
1	order paid
2	order shipped
```

| Windows (`build.bat`) | Linux / macOS (`Makefile`) | Action |
|---|---|---|
| `.\build.bat` | `make` | Build `streamlog-server`, `streamlog-cli`, and `streamlog-bench` |
| `.\build.bat test` | `make test` | Download GoogleTest 1.17.0 (SHA-256 verified), build & run all 48 tests |
| `.\build.bat bench` | `make bench` | Build & run `streamlog-bench --local` against an ephemeral TCP broker |
| `.\build.bat clean` | `make clean` | Delete all build directories (`build/` and `build-*/`) |
| — | `make test SANITIZE=thread` | Build & run tests under ThreadSanitizer (isolated in `build-sanitize/`) |
| — | `make run` | Build and launch `streamlog-server` |

---

## CLI & Server Reference

Numeric CLI arguments are parsed with `std::from_chars` (`include/streamlog/args.hpp`), rejecting trailing characters (`12abc`), negative values, and integer overflow.

<details open>
<summary><b>streamlog-server</b></summary>

```text
streamlog-server [--host 127.0.0.1] [--port 9092] [--data-dir ./data]
                 [--max-segment-bytes 10485760] [--flush-interval-ms 1000]
                 [--log-level debug|info|warn|error] [--config <file>]
```

| Flag | Default | Description |
|---|---|---|
| `--host` | `127.0.0.1` | IPv4 bind address (local-only by default because there is no auth/TLS) |
| `--port` | `9092` | TCP port (`0` lets the OS pick an ephemeral free port) |
| `--data-dir` | `./data` | Root directory for `.lock`, `offsets.dat`, and `<topic>/<partition>/*.log` |
| `--max-segment-bytes` | `10485760` (`10 MiB`) | Roll active segment to a new file once `size + record_size` exceeds this |
| `--flush-interval-ms` | `1000` (`1 s`) | Background flusher wake interval (at least `1`); bounds power-loss exposure |
| `--log-level` | `info` | Lowest level written to stderr: `debug` (also shows dropped clients), `info`, `warn`, `error` |
| `--config` | *(none)* | Read options from a file; see below |

The server needs no configuration. To keep settings in a file, copy [`config.example`](config.example), which documents every option and its default:

```console
$ cp config.example streamlog.conf
$ ./build/streamlog-server --config streamlog.conf
```

The file holds `name = value` lines using the flag names without `--`; lines starting with `#` are comments. Flags on the command line win over the file.

</details>

<details open>
<summary><b>streamlog-cli</b></summary>

```text
streamlog-cli [--host 127.0.0.1] [--port 9092] <command>
  create  <topic> <partitions>
  produce <topic> <partition> [message...]   without messages: reads one per stdin line
  consume <topic> <partition> [options]
      --from <offset>   start offset (default: group's committed offset, or 0)
      --group <name>    resume from committed offset & commit after printing each batch
      --max <count>     stop after reading this many messages
      --follow          poll every 200 ms for newly appended messages
```

<sub>Note: `streamlog-cli consume` requests up to `500` records per `FETCH` frame (subject to the broker's `1 MiB` fetch byte cap). If `--from` is provided alongside `--group`, `--from` overrides the initial read position while subsequent batches still commit progress to the group.</sub>

</details>

<details>
<summary><b>streamlog-bench</b></summary>

```text
streamlog-bench [--host 127.0.0.1] [--port 9092] [--messages 100000] [--size 100]
                [--local]   start a temporary in-process broker over TCP loopback
```

Creates a fresh topic (`bench-<epoch_ns>`), sends `--messages` payloads of `--size` bytes sequentially (recording per-RPC round-trip latency in µs for avg, p50, p99, max), then drains the entire topic in `1,000`-record batches.

</details>

---

## Architecture

<div align="center">
  <img src="docs/assets/architecture-flow.svg" alt="StreamLog Layered Architecture and Animated Data Flow" width="100%" />
</div>

### Strict Layering

Every layer only depends on the layer directly beneath it:

1. **Client Layer (`cli/`, `client.hpp`)**: `streamlog-cli`, `streamlog-bench`, and the blocking `Client` RPC wrapper (one `Client` per thread).
2. **Networking Layer (`socket.hpp`, `protocol.hpp`, `server.hpp`)**: Platform-agnostic TCP sockets with `TCP_NODELAY`, length-prefixed framing, an accept thread polling at `100 ms`, and one worker thread per connection. `Server::handle()` decodes frames and dispatches into `Broker`.
3. **Broker Core (`broker.hpp`, `offset_store.hpp`)**: Pure storage orchestration with **zero networking code** — allowing unit tests to exercise topics, partitions, offsets, and flushing directly without sockets. Holds the exclusive `.lock` file and owns the background `flusher_` thread.
4. **Storage Engine (`partition.hpp`, `segment.hpp`, `record.hpp`)**: Per-partition turnstile + shared/exclusive locking, segment rolling, startup recovery, sparse indexing (`1` entry per `100` records), and `64 KiB` chunked `RecordReader`.
5. **OS & Codec Primitives (`file.hpp`, `bytes.hpp`, `crc32.hpp`)**: Big-endian bounds-checked `ByteReader`/`ByteWriter`, lookup-table IEEE 802.3 CRC-32, and all OS calls isolated inside `file_windows.cpp`, `file_posix.cpp`, and `socket.cpp`.

```mermaid
flowchart TB
    subgraph Clients["Clients"]
        CLI["streamlog-cli<br/>create / produce / consume"]
        Bench["streamlog-bench<br/>--local / TCP"]
        Lib["Client (client.hpp)<br/>blocking TCP RPC"]
    end

    subgraph Proc["streamlog-server process"]
        subgraph Net["TCP Front End"]
            Sock["Socket<br/>Winsock2 / BSD + TCP_NODELAY"]
            Proto["Protocol<br/>4B len + 1B type + payload"]
            Srv["Server<br/>accept_loop (100 ms) + 1 thread/client"]
        end

        subgraph Core["Broker Core (no networking)"]
            Brk["Broker<br/>topics_mutex_ (shared_mutex)"]
            Off["OffsetStore<br/>flush_mutex_ + mutex_"]
            Fl["Flusher Thread<br/>wait_for(flush_interval)"]
        end

        subgraph Store["Storage Engine"]
            Part["Partition<br/>turnstile_ + shared_mutex"]
            Seg["Segment<br/>20-digit .log + sparse index"]
            Rec["Record / RecordReader<br/>24B header + CRC-32 + 64 KiB buf"]
        end
    end

    subgraph Disk["Data Directory (./data)"]
        Lock[(".lock<br/>exclusive guard")]
        Logs[("topic/partition/*.log<br/>append-only segments")]
        OffF[("offsets.dat<br/>atomic snapshot")]
    end

    CLI & Bench --> Lib --> Sock
    Sock <--> Proto <--> Srv --> Brk
    Brk --> Part --> Seg --> Rec --> Logs
    Brk --> Off --> OffF
    Brk -.-> Lock
    Fl -.->|"sync() (shared lock)"| Part
    Fl -.->|"flush() (snapshot)"| Off
```

---

## Dynamic Workflows

Every major runtime path is documented step-by-step below. Editable **Eraser.io** versions live in [`docs/architecture/`](docs/architecture/).

### 1. Atomic Topic Creation

Topic names double as filesystem directories, so `Broker::create_topic()` enforces strict sanitization, guards against case-insensitive filesystem collisions (e.g., `"Orders"` vs `"orders"` on Windows/macOS), and uses a **hidden staging directory + rename** so a crash can never leave a half-created topic behind.

```mermaid
flowchart LR
    Req["CREATE_TOPIC<br/>(name, partitions)"] --> Name{"Valid name?<br/>1..200 chars, [A-Za-z0-9._-]<br/>no leading/trailing '.'<br/>not prefix 'offsets.dat'"}
    Name -- No --> E1["Status 1: BadRequest"]
    Name -- Yes --> Parts{"1 ≤ partitions ≤ 256?"}
    Parts -- No --> E1
    Parts -- Yes --> Lock["unique_lock(topics_mutex_)"]
    Lock --> Exists{"In topics_ map OR<br/>fs::exists(data_dir/name)?"}
    Exists -- Yes --> E2["Status 3: TopicExists"]
    Exists -- No --> Stage["Remove & recreate<br/>data_dir/.new-topic/{0..N-1}"]
    Stage --> Sync1["sync_directory(.new-topic)"]
    Sync1 --> Rename["fs::rename(.new-topic, data_dir/name)"]
    Rename --> Sync2["sync_directory(data_dir)"]
    Sync2 --> Open["open_topic() → Partition instances<br/>register in topics_ map"]
    Open --> OK["Status 0: OK"]
```

---

### 2. Produce & Segment Rolling

`PRODUCE` returns as soon as the encoded record lands in the OS page cache. Because `Segment::append()` updates `size_`, `next_offset_`, and the sparse index **only after `file_.write_at()` succeeds**, a failed write (e.g. disk full) never leaves phantom offsets in memory.

```mermaid
sequenceDiagram
    autonumber
    participant P as Producer (Client)
    participant S as Server Thread
    participant B as Broker
    participant Pa as Partition
    participant Se as Active Segment
    participant OS as OS Page Cache / Disk
    participant F as Flusher Thread

    P->>S: Frame [len | Op=2 PRODUCE | topic, part, blob]
    S->>B: produce(topic, part, payload)
    B->>B: verify payload.size() ≤ 1 MiB
    B->>Pa: find_partition() under shared_lock(topics_mutex_)

    rect rgb(35, 45, 65)
        Note over Pa: Fair Write Entry (Turnstile)
        Pa->>Pa: lock turnstile_ (blocks new readers)
        Pa->>Pa: unique_lock(mutex_) (drains active readers)
        Pa->>Pa: unlock turnstile_
    end

    Pa->>Pa: assign offset = next_offset_, timestamp = now_ms()

    alt active_size > 0 AND active_size + record_size > max_segment_bytes
        Pa->>Se: truncate_tail() + sync() (old segment made durable)
        Pa->>Se: create <next_offset:020>.log + sync_directory()
    end

    Pa->>Se: append(record)
    Se->>Se: encode 24B BE header + continuous CRC-32(header, payload)
    Se->>OS: file_.write_at(bytes, size_)
    Se->>Se: if (offset - base_offset) % 100 == 0 → push IndexEntry
    Se->>Se: size_ += bytes, next_offset_ = offset + 1
    Pa->>Pa: dirty_ = true, unlock mutex_
    Pa-->>B: return assigned offset
    B-->>S: offset (u64)
    S-->>P: Frame [len | Status=0 OK | u64 offset]

    Note over F,OS: Asynchronous Durability Loop (default: 1000 ms)
    F->>Pa: lock_for_reading() (readers keep running!)
    alt dirty_.exchange(false) == true
        Pa->>OS: FlushFileBuffers() / fsync()
        Note right of Pa: On error: restores dirty_ = true
    end
```

---

### 3. Consume & Consumer Groups (At-Least-Once)

StreamLog implements **at-least-once delivery** in `streamlog-cli`: batches are printed and flushed to `stdout` **before** calling `COMMIT_OFFSET`. If the consumer crashes between printing and committing, messages are replayed rather than silently lost.

```mermaid
sequenceDiagram
    autonumber
    participant C as Consumer (CLI)
    participant S as Server Thread
    participant B as Broker
    participant O as OffsetStore
    participant Pa as Partition
    participant Se as Segment(s)

    opt --group specified AND --from omitted
        C->>S: Frame [Op=5 FETCH_OFFSET | group, topic, part]
        S->>B: committed_offset(key)
        B->>B: find_partition() (validates topic/part exists)
        B->>O: committed(key) under mutex_
        O-->>C: Frame [Status=0 | found(u8), offset(u64)]
    end

    loop while remaining > 0
        C->>S: Frame [Op=3 FETCH | topic, part, offset, min(remaining, 500)]
        S->>B: fetch(topic, part, offset, max_records)
        B->>Pa: fetch(offset, max_records, 1 MiB)
        Pa->>Pa: lock_for_reading() (turnstile_ → shared_lock)

        alt offset > end_offset
            Pa-->>C: Frame [Status=4 OffsetOutOfRange | message]
        else valid range
            loop until count == max_records OR offset == end_offset OR bytes > 1 MiB
                Pa->>Se: segment_for(offset) (upper_bound on base_offset)
                Se->>Se: reader_at(offset) (sparse index + forward scan)
                Se-->>Pa: verified Record (CRC-32 checked)
            end
            Pa-->>C: Frame [Status=0 | end_offset, count, records[]]
        end

        C->>C: print "offset\tpayload\n" & stdout.flush()

        opt --group specified AND count > 0
            C->>S: Frame [Op=4 COMMIT_OFFSET | group, topic, part, next_offset]
            S->>B: commit_offset(key, next_offset)
            B->>B: verify group non-empty & offset ≤ end_offset
            B->>O: offsets_[key] = next_offset; dirty_ = true
            O-->>C: Frame [Status=0 OK]
        end

        alt offset == end_offset AND --follow
            C->>C: sleep 200 ms & poll again
        else offset == end_offset
            Note over C: exit loop
        end
    end
```

---

### 4. Offset Lookup via Sparse Index

To keep memory usage ~**100× smaller** than a full per-record offset index, each `Segment` stores one `{offset, position}` entry every `kIndexInterval = 100` records. Reading an arbitrary offset takes two binary searches plus at most 99 sequential in-buffer scans (serviced from `RecordReader`'s `64 KiB` chunk buffer).

```mermaid
flowchart LR
    Target["Requested Offset: 78,507"] --> S1["1. Binary Search Segments<br/>std::ranges::upper_bound(base_offset)"]
    S1 --> SegFound["Segment 00000000000000078251.log<br/>(covers offsets 78,251 .. end)"]
    SegFound --> S2["2. Binary Search Sparse Index<br/>entries at base + 0, +100, +200, +300..."]
    S2 --> Entry["Closest entry ≤ 78,507:<br/>offset 78,451 → byte pos 0x1F480"]
    Entry --> S3["3. Forward Scan (RecordReader)<br/>64 KiB chunk buffer, verify CRC-32"]
    S3 --> Hit["Skip 56 records → Return offset 78,507<br/>(≤ 1 syscall when cached in 64 KiB chunk)"]
```

<sub>Note: For `Partition::fetch()`, the `1 MiB` byte limit is checked **after** adding a record — if the first record alone exceeds `1 MiB` (e.g., an exact `1 MiB` payload plus its `24 B` header), that single record is still returned so consumers always make forward progress.</sub>

---

### 5. Background Flusher & Graceful Shutdown

A `SIGINT` / `SIGTERM` / `SIGBREAK` handler only flips an `std::atomic<bool>` flag — nothing unsafe ever runs in signal context. Reverse destruction order guarantees every in-flight client request completes before the final disk sync.

```mermaid
sequenceDiagram
    autonumber
    participant OS as OS Signal (Ctrl+C)
    participant M as main()
    participant Srv as ~Server()
    participant Acc as accept_loop Thread
    participant Cli as Client Thread(s)
    participant Brk as ~Broker()
    participant Fl as Flusher Thread
    participant Off as OffsetStore

    OS->>M: SIGINT / SIGTERM / SIGBREAK
    M->>M: stop_requested = true
    Note over M: main loop wakes within 100 ms

    M->>Srv: destroy Server first
    Srv->>Acc: stopping_ = true, accept_thread_.join()
    loop every active Connection
        Srv->>Cli: socket.shutdown() (+ CancelIoEx on Windows)
        Srv->>Cli: connection.thread.join()
    end

    M->>Brk: destroy Broker second
    Brk->>Fl: stopping_ = true, stop_signal_.notify_one()
    Fl->>Fl: final flush_all() round

    loop every Partition (isolated try/catch)
        Fl->>Fl: partition->sync()
        Note right of Fl: one failure never blocks others
    end

    Fl->>Off: offsets_.flush()
    Note over Off: lock flush_mutex_ → copy map under mutex_<br/>→ release mutex_ → write offsets.dat.tmp<br/>→ sync() → close() → rename() → sync_directory()
    Brk->>Fl: flusher_.join()
    Brk->>OS: ~File() closes .lock (OS releases lock)
```

---

### 6. Startup & Crash Recovery

Every record carries a CRC-32 over its header fields and payload. On startup, `Segment::recover()` scans every `.log` file sequentially to verify integrity and rebuild the sparse index from scratch.

```mermaid
flowchart TD
    Start(["streamlog-server startup"]) --> FD["raise_open_file_limit()<br/>(up to 10,240 FDs on POSIX)"]
    FD --> Lock["File::open_exclusive(data_dir/.lock)"]
    Lock --> Locked{"Held by another<br/>broker?"}
    Locked -- Yes --> FailLock(["Abort: directory in use"])
    Locked -- No --> OffExist{"offsets.dat exists?"}
    OffExist -- Yes --> LoadOff["Read offsets.dat & verify trailing CRC-32"]
    LoadOff --> OffOK{"CRC valid?"}
    OffOK -- No --> FailOff(["Abort: corrupt offsets.dat"])
    OffOK -- Yes --> Scan
    OffExist -- No --> Scan["Scan data_dir subdirs<br/>(skip dotfiles, contiguous 0..N-1)"]
    Scan --> Sort["Per partition: sort *.log by base offset"]
    Sort --> Gap{"base_offset ==<br/>expected next_offset?"}
    Gap -- No --> FailGap(["Abort: missing records"])
    Gap -- Yes --> Rec["Segment::recover()<br/>verify offset continuity, length ≤ 1 MiB, CRC-32<br/>rebuild sparse index (every 100th)"]
    Rec --> Inv{"invalid_bytes > 0?"}
    Inv -- No --> Ready(["Start Flusher thread & TCP Server"])
    Inv -- Yes --> IsLast{"Is this the active<br/>(last) segment?"}
    IsLast -- Yes --> Trunc["Log warning, truncate_tail() + sync()<br/>(cleanly removes torn write)"]
    IsLast -- No --> FailOld(["Abort: corrupt closed segment<br/>(never silently drop durable data)"])
    Trunc --> Ready
```

> **Why distinguish active vs. older segments?** Whenever a segment rolls, `Partition::roll_segment()` calls `truncate_tail()` (which calls `sync()`) on the completed segment *before* creating the next one. Therefore, corruption in an older segment cannot be a torn write from a tail crash — failing loudly protects against silent data loss.

---

## Storage & Binary Formats

```text
data/
├── .lock                          # Exclusive single-broker lock (OS-managed)
├── offsets.dat                    # Atomic CRC-32-protected consumer group snapshot
└── orders/
    ├── 0/
    │   ├── 00000000000000000000.log   # Closed segment (base offset 0, synced on roll)
    │   └── 00000000000000078251.log   # Active segment (base offset 78,251)
    └── 1/
        └── 00000000000000000000.log
```

<div align="center">
  <img src="docs/assets/record-and-frame-layout.svg" alt="StreamLog Binary Formats: Record, Wire Frame, and Offsets Snapshot" width="100%" />
</div>

- **Endianness**: All integers on disk and on the wire are **big-endian** (CPU-independent network byte order), implemented via `ByteWriter` and bounds-checked `ByteReader` in `include/streamlog/bytes.hpp`.
- **Zero-copy continuous CRC-32**: `record_checksum()` computes `crc32(payload, crc32(header_bytes))`, avoiding copying the payload adjacent to the 20-byte header.
- **Length validation before allocation**: Both `RecordReader::next()` (`length ≤ 1 MiB`) and `receive_frame()` (`1 ≤ length ≤ 2 MiB`) validate lengths *before* reading or allocating, blocking malformed/corrupt huge-allocation attacks.
- **Segment naming**: Files are formatted with `std::format("{:020}.log", base_offset)` so lexicographical directory order matches numeric offset order across the full 64-bit range.

---

## Wire Protocol

Every request and response uses a single framing envelope:

```text
[4B length (big-endian u32)][1B opcode or status (u8)][payload (length - 1 bytes)]
```

Primitive encodings:
- `str` = `[2B u16 length][UTF-8 bytes]` (max `65,535 B`)
- `blob` = `[4B u32 length][raw bytes]` (payloads capped at `1 MiB` by `Broker`)

### Request Opcodes

| Opcode | Name | Request Payload | Success Response Payload (`Status = 0`) |
|---:|---|---|---|
| `1` | `CREATE_TOPIC` | `str topic, u32 partitions` | *(empty)* |
| `2` | `PRODUCE` | `str topic, u32 partition, blob message` | `u64 offset` |
| `3` | `FETCH` | `str topic, u32 partition, u64 offset, u32 max_records` | `u64 end_offset, u32 count, count × (u64 offset, u64 timestamp_ms, blob message)` |
| `4` | `COMMIT_OFFSET` | `str group, str topic, u32 partition, u64 offset` | *(empty)* |
| `5` | `FETCH_OFFSET` | `str group, str topic, u32 partition` | `u8 found, u64 offset` |

### Response Status Codes

| Status | Enum | Meaning | Connection Behavior |
|---:|---|---|---|
| `0` | `Status::Ok` | Request succeeded | Stays open |
| `1` | `Status::BadRequest` | Invalid topic name, bad partition count, payload > 1 MiB, empty group, unknown opcode, or a request that is too short or has bytes left over | Stays open (error text in payload) |
| `2` | `Status::UnknownTopic` | Topic or partition does not exist | Stays open (error text in payload) |
| `3` | `Status::TopicExists` | Topic already exists in map or on disk (case-insensitive check) | Stays open (error text in payload) |
| `4` | `Status::OffsetOutOfRange` | `fetch` or `commit_offset` requested past `end_offset` | Stays open (error text in payload) |
| `5` | `Status::InternalError` | Unexpected broker/storage exception | Stays open (`"internal error"` in payload) |

If framing itself is invalid (`length == 0` or `length > 2 MiB`) or the TCP stream closes mid-frame, only that client's thread is terminated — all other clients continue unaffected.

---

## Concurrency & Turnstile Design

### Lock Hierarchy

| Lock | Owner | Scope | Guarantees |
|---|---|---|---|
| `topics_mutex_` (`shared_mutex`) | `Broker` | Protects `topics_` map only | Released before partition I/O; topics are never deleted so `Partition*` stays valid |
| `turnstile_` (`mutex`) | `Partition` | Fair admission gate | Prevents Linux `std::shared_mutex` writer starvation |
| `mutex_` (`shared_mutex`) | `Partition` | Segment vector & active writes | Exclusive for `append()`; shared for `fetch()` and `sync()` |
| `flush_mutex_` (`mutex`) | `OffsetStore` | Serializes disk snapshots | Always acquired **before** `OffsetStore::mutex_` (deadlock-free) |
| `mutex_` (`mutex`) | `OffsetStore` | In-memory offset map & `dirty_` | Released before writing `offsets.dat.tmp` so commits never stall on disk |
| `connections_` (lock-free) | `Server` | Active client list | Touched only by `accept_thread_`, and by `~Server()` after joining it |

### Why the Turnstile Matters

`std::shared_mutex` makes **no fairness guarantee**. On Linux (`pthread_rwlock_t` default), a steady stream of concurrent readers can starve a waiting writer almost indefinitely — StreamLog's `ConcurrentAppendsAndFetchesStayConsistent` test stalled for **117 seconds** without it.

```mermaid
flowchart LR
    subgraph Writer["Writer (append)"]
        W1["lock turnstile_"] --> W2["unique_lock mutex_<br/>(waits for current readers only)"]
        W2 --> W3["unlock turnstile_"]
        W3 --> W4["roll/append/dirty_ = true"]
    end

    subgraph Reader["Reader (fetch / sync)"]
        R1["lock turnstile_<br/>(queues behind waiting writer)"] --> R2["shared_lock mutex_<br/>(parallel with other readers)"]
        R2 --> R3["unlock turnstile_ immediately"]
        R3 --> R4["read_at() / fsync()"]
    end
```

- **During `Partition::sync()`**: `sync()` acquires only the **shared** lock, so consumers already reading keep flowing while a slow disk flush runs; writers wait until the active segment finishes syncing.
- **Parallel disk reads**: Neither `OVERLAPPED` reads (Windows) nor `pread()` (POSIX) touch a shared OS file cursor, making concurrent `fetch()` calls genuinely parallel.

---

## Cross-Platform OS Abstraction

All OS-specific code lives strictly in 3 files: `src/file_windows.cpp`, `src/file_posix.cpp`, and the top of `src/socket.cpp`.

| Concern | Windows (`Win32` / `Winsock2`) | Linux / macOS (`POSIX` / `BSD`) |
|---|---|---|
| Positional I/O | `ReadFile` / `WriteFile` with `OVERLAPPED` (chunked ≤ `1 GiB`) | `pread()` / `pwrite()` with `EINTR` retry |
| Durability sync | `FlushFileBuffers()` | `fsync()` with `EINTR` retry |
| Directory durability | No-op (NTFS journals directory renames automatically) | `File(dir, Read).sync()` |
| Truncate | `SetFileInformationByHandle(FileEndOfFileInfo)` | `ftruncate()` |
| Atomic file replace | `write .tmp → sync → close() → rename` (`close()` required before Windows rename) | `write .tmp → sync → close() → rename → sync_directory` |
| Single-broker lock | `CreateFileW` with share mode `0` (`ERROR_SHARING_VIOLATION`) | `flock(LOCK_EX \| LOCK_NB)` (`EWOULDBLOCK`) |
| Open file limit | No-op (Win32 handles scale well past POSIX defaults) | `setrlimit(RLIMIT_NOFILE, min(max, 10240))` |
| Socket listen option | `SO_EXCLUSIVEADDRUSE` (prevents port hijacking) | `SO_REUSEADDR` (fast restart over `TIME_WAIT`) |
| Send closed peer | `send(..., 0)` | `send(..., MSG_NOSIGNAL)` (avoids `SIGPIPE`) |
| Wake blocked `recv()` | `shutdown(SD_BOTH)` + `CancelIoEx()` | `shutdown(SHUT_RDWR)` |
| Stop signal | `SIGINT`, `SIGTERM`, `SIGBREAK` | `SIGINT`, `SIGTERM` |

---

## Durability & Failure Semantics

`PRODUCE` acknowledges once the data is in the OS page cache. The background flusher forces modified segments and offset snapshots to disk every `flush_interval` (default `1,000 ms`).

| Failure Scenario | What Happens to Acknowledged Messages & Offsets |
|---|---|
| **Broker crash (`SIGKILL` / Task Manager)** | **Safe** — page cache belongs to the OS kernel; next startup truncates any partial tail record |
| **Power loss / kernel panic** | May lose up to ~`flush_interval` (`1 s` default) of recent appends and offset commits |
| **Crash mid-`offsets.dat` write** | Safe — atomic `.tmp → sync → rename` leaves either the complete old or complete new snapshot |
| **Power loss keeps a commit but loses the records it covers** | On startup the group is moved back to the end of the recovered log (with a warning), so it does not skip new records that reuse those offsets |
| **Crash mid-topic creation** | Safe — `.new-topic` staging directory is wiped on next creation attempt |
| **Crash leaving `.lock` behind** | Safe — OS automatically releases file locks on process termination |
| **Corruption in active segment** | Detected via CRC-32; truncated at first bad record on startup with stderr warning |
| **Corruption in closed segment or `offsets.dat`** | Broker refuses to start loudly rather than silently dropping durable data |
| **Disk flush error on one partition** | Logged to stderr; `dirty_` is restored to `true` and retried next round; other partitions & `offsets.dat` still flush |
| **Thread creation limit hit in `accept_loop`** | That single client is dropped cleanly; existing connections and broker stay alive |
| **Consumer crashes between print & commit** | At-least-once: batch is re-delivered on restart; no committed messages are skipped |

---

## Repository Layout & Module Map

```text
StreamLog/
├── build.bat                        # Windows build, test, bench & clean script (-static -lws2_32)
├── config.example                   # Documented server options with their defaults
├── Makefile                         # Linux / macOS build, test, sanitizer, run & bench script
├── .github/workflows/ci.yml         # GitHub Actions CI (windows-latest + ubuntu-latest)
├── docs/
│   ├── presentation/
│   │   └── index.html               # Self-contained animated 8-slide interactive deck
│   ├── architecture/
│   │   ├── README.md                # Guide for opening/editing the Eraser files
│   │   ├── streamlog-architecture.eraser
│   │   └── streamlog-workflows.eraser
│   └── assets/
│       ├── hero-banner.svg          # Animated streaming pipeline hero banner
│       ├── architecture-flow.svg    # Animated layered architecture & flow diagram
│       └── record-and-frame-layout.svg
├── include/streamlog/
│   ├── args.hpp                     # Strict unsigned integer CLI parsing (std::from_chars)
│   ├── bytes.hpp                    # Big-endian ByteWriter & bounds-checked ByteReader
│   ├── log.hpp                      # Leveled logging to stderr
│   ├── server_config.hpp            # Server options from flags and --config files
│   ├── crc32.hpp                    # Continuable IEEE 802.3 CRC-32 checksum
│   ├── error.hpp                    # Status codes (0..5) & BrokerError exception
│   ├── file.hpp                     # Cross-platform RAII positional File & atomic replace
│   ├── socket.hpp                   # Cross-platform RAII TCP Socket (Winsock2 / BSD)
│   ├── record.hpp                   # Record layout, encode_record, buffered RecordReader
│   ├── segment.hpp                  # Single append-only .log file & sparse index
│   ├── partition.hpp                # Rolling, turnstile locking, startup recovery
│   ├── offset_store.hpp             # Consumer group offset map & atomic CRC snapshot
│   ├── broker.hpp                   # Topics, .lock guard, atomic staging, flusher thread
│   ├── protocol.hpp                 # Length-prefixed TCP framing & opcodes (1..5)
│   ├── server.hpp                   # Accept loop & thread-per-client dispatcher
│   └── client.hpp                   # Blocking RPC client library
├── src/                             # Matching .cpp implementations + main.cpp
│   ├── file.cpp                     # Shared write_file_atomically()
│   ├── file_windows.cpp             # Win32 implementation
│   ├── file_posix.cpp               # POSIX implementation
│   └── main.cpp                     # CLI flags, signal handling, lifecycle order
├── cli/
│   ├── client.cpp                   # streamlog-cli executable
│   └── bench.cpp                    # streamlog-bench executable (supports --local)
└── tests/
    └── test_streamlog.cpp           # 48 GoogleTest unit & integration tests
```

---

## Limits, Constants & Validation Rules

| Constant / Rule | Value | Where Defined |
|---|---|---|
| `kRecordHeaderSize` | `24 bytes` (`8 + 4 + 8 + 4`) | `include/streamlog/record.hpp` |
| `kMaxPayloadSize` | `1 MiB` (`1,048,576 B`) | `include/streamlog/record.hpp` |
| `kReadChunkSize` | `64 KiB` (`65,536 B`) | `src/record.cpp` |
| `kIndexInterval` | Every `100` records | `include/streamlog/segment.hpp` |
| `kMaxFetchBytes` | `1 MiB` (`1,048,576 B`) | `src/broker.cpp` |
| `kMaxFrameSize` | `2 MiB` (`2,097,152 B`) | `include/streamlog/protocol.hpp` |
| `kMaxPartitions` | `256` per topic (`1..256`) | `src/broker.cpp` |
| Default `max_segment_bytes` | `10 MiB` (`10,485,760 B`) | `include/streamlog/broker.hpp` |
| Default `flush_interval` | `1,000 ms` | `include/streamlog/broker.hpp` |
| Topic name rules | `1..200` chars; `[A-Za-z0-9._-]`; no leading/trailing `.`; cannot start with `offsets.dat` | `src/broker.cpp` |
| CLI fetch batch / follow poll | `500` records / `200 ms` | `cli/client.cpp` |
| Benchmark fetch batch | `1,000` records | `cli/bench.cpp` |
| Accept loop shutdown poll | `100 ms` | `src/server.cpp` |
| `RLIMIT_NOFILE` target (POSIX) | `min(rlim_max, 10240)` | `src/file_posix.cpp` |
| `ByteWriter::put_string` max | `65,535 B` (`UINT16_MAX`) | `include/streamlog/bytes.hpp` |

---

## Editable Architecture Files (Eraser.io)

All architecture and workflow diagrams are also stored as editable **Eraser.io DSL** files so you can open, tweak, re-layout, and export them at high resolution:

| File | Diagram Type | Contents |
|---|---|---|
| [`docs/architecture/streamlog-architecture.eraser`](docs/architecture/streamlog-architecture.eraser) | Architecture Diagram | Clients → TCP Front End → Broker Core → Storage Engine → OS Layer → Disk Layout |
| [`docs/architecture/streamlog-workflows.eraser`](docs/architecture/streamlog-workflows.eraser) | Sequence & Flowchart | Produce & Segment Rolling, Consume & Consumer Groups (at-least-once), Startup & Crash Recovery |
| [`docs/architecture/README.md`](docs/architecture/README.md) | Guide | Step-by-step instructions to import/open the `.eraser` files in [app.eraser.io](https://app.eraser.io) |

---

## Benchmarks

```bat
.\build.bat bench
.\build\streamlog-bench --local --size 1024
```

Measured on Windows (`100,000` messages × `100 bytes`, `windows-latest` GitHub Actions runners, GCC 15.2, median of 4 runs per metric):

| Metric | Machine A | Machine B |
|---|---:|---:|
| **Produce throughput** | **32,480 msgs/sec** | **13,341 msgs/sec** |
| Average produce latency | 30.8 µs | 74.9 µs |
| p50 produce latency | 28.9 µs | 75.6 µs |
| **p99 produce latency** | **49.5 µs** | **124.0 µs** |
| **Consume throughput** | **1,300,979 msgs/sec** | **769,112 msgs/sec** |

<sub>Same binary on both VMs — variance reflects shared cloud hardware. Local desktop/laptop SSDs will differ.</sub>

**How to interpret these numbers:**
- The single producer is synchronous (1 message in flight per RTT), so produce throughput measures loopback round-trip + OS page-cache write overhead, not raw disk bandwidth.
- Acknowledge latency does **not** wait for `FlushFileBuffers` / `fsync`.
- Consume throughput is orders of magnitude higher because each `FETCH` batches up to `1,000` records straight from the page cache.

---

## Tests & CI

Every push and PR to `main` runs **build, 48 GoogleTest cases, and `streamlog-bench --local`** on both `windows-latest` and `ubuntu-latest` (`.github/workflows/ci.yml`). GoogleTest 1.17.0 is fetched automatically and verified against its pinned SHA-256 checksum.

| Suite | Count | What It Verifies |
|---|---:|---|
| `Crc32` | 2 | Known IEEE test vector & incremental/continued CRC calculation |
| `Bytes` | 4 | Round-trip field types, big-endian layout, bounds checking, leftover-data rejection |
| `ConfigTest` | 4 | `config.example` matches the defaults, flags win over the file, bad values, errors name the line |
| `FileTest` | 3 | EOF handling, atomic write with no leftover `.tmp`, missing file errors |
| `RecordTest` | 3 | Exact 24B header layout, ordered reads, single-bit corruption detection |
| `SegmentTest` | 3 | 20-digit naming, sparse index lookup for every offset, index recovery |
| `PartitionTest` | 11 | Sequential offsets, fetch bounds, `max_bytes` progress, oversized reject, rolling, restart rebuild, **torn write cut at every single byte**, bad tail checksum, corrupt older segment refusal, concurrent readers & writers |
| `OffsetStoreTest` | 3 | Key isolation, restart persistence, corrupt file rejection |
| `BrokerTest` | 6 | Separate partition dirs, caller validation, topic/offset restart, periodic background flush, commits never past recovered data, `.lock` exclusion |
| `ServerTest` | 9 | Full TCP RPCs, recoverable errors keeping socket open, exact `1 MiB` payload round-trip, concurrent clients, byte-by-byte frames, invalid lengths, malformed requests, abrupt disconnects, clean shutdown disconnecting idle clients |

---

## Design Limitations

Intentional omissions that keep StreamLog small, readable, and easy to reason about:

- **No replication** — single node; a lost disk means lost data.
- **No retention / compaction** — segment files grow indefinitely until removed manually.
- **Client-chosen partitioning & no consumer rebalancing** — producers specify the partition; consumer groups track offsets per partition without dividing partitions across group instances.
- **No authentication or TLS** — binds to `127.0.0.1` by default.
- **Thread-per-client model** — well-suited to hundreds of concurrent connections, not tens of thousands (where `epoll`/`IOCP` would be used).
