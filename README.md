# memkv-c

[![C11 Build, Valgrind & CI](https://github.com/Georgi176/memkv-c/actions/workflows/ci.yml/badge.svg)](https://github.com/Georgi176/memkv-c/actions/workflows/ci.yml)

Zero-dependency, Redis-inspired **in-memory Key-Value store and multiplexed TCP server** written in strict **C11** (`-Wall -Wextra -Wpedantic -Werror`). Built for systems engineering, hackathons, and backend caching prototypes.

## Features

- **FNV-1a Hash Table + Dynamic Rehashing**: Separate-chaining hash map that automatically doubles bucket capacity when load factor exceeds `0.75`.
- **Per-Key TTL Expiration**: Supports `SET key value EX <seconds>` and `TTL key` with both lazy eviction on read and periodic active sweeps.
- **Append-Only Log (AOF) Persistence**: Optional write-ahead log (`--aof`) that replays non-expired `SET` and `DEL` operations on startup.
- **POSIX `poll()` Multiplexed TCP Server**: Handles up to 128 concurrent clients in a single-threaded event loop over a clean line protocol (`PING`, `SET`, `GET`, `DEL`, `TTL`, `STATS`, `QUIT`).
- **Memory-Safe & Verified**: Tested with unit tests, `cppcheck`, and **Valgrind** (`0 bytes` leaked).

## Build & Run

```bash
# Build with Make (or CMake + CTest)
make

# Run built-in feature demo
./build/memkv demo

# Start TCP server on port 6379 with AOF persistence
./build/memkv serve --port 6379 --aof data.aof

# Connect from another terminal (e.g. nc)
printf "SET lang C11 EX 60\nGET lang\nTTL lang\nSTATS\nQUIT\n" | nc 127.0.0.1 6379
```

## Quality Checks

```bash
make test
make check      # cppcheck
make valgrind   # Valgrind leak check
```

## License

MIT
