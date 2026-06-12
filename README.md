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
