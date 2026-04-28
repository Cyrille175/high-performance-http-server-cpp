# hpserver — High-Performance HTTP Server in C++20

A from-scratch HTTP server in modern C++ focused on **low-latency** and
**efficient concurrency** — not just throughput.

> Status: 🚧 Work in progress. Following a 4-week roadmap.

## Goals

- Master low-level network programming (BSD sockets, epoll, non-blocking I/O).
- Build an event-driven, multi-threaded server using the **reactor pattern**.
- Optimize the hot path with **lock-free data structures**, cache-line alignment,
  and zero-copy I/O.
- Measure rigorously: throughput, p50/p99/p99.9 latency, comparison vs nginx.

## Roadmap

- [x] Week 1 — Project setup, CMake, CI, basic socket listener.
- [x] Week 1 — HTTP/1.1 state-machine parser, basic routing, keep-alive.
- [ ] Week 1 — Chunked transfer-encoding, real Router with path params.
- [ ] Week 2 — Edge-triggered epoll, reactor pattern, thread pool, sendfile.
- [ ] Week 3 — Lock-free queues, buffer pools, latency histograms.
- [ ] Week 4 — Benchmarks vs nginx, flame graphs, final documentation.

## Design notes

A few non-obvious choices, in case anyone asks:

- **State-machine parser** rather than regex or a generated parser. It's
  incremental (can be fed byte-by-byte, which we'll need for non-blocking I/O)
  and zero-copy (fields are `string_view`s into the original buffer).
- **No exceptions in the hot path.** The parser returns a `ParseStatus` enum.
  Exceptions are great for setup errors but unpredictable for latency.
- **Fixed-size header array** (32 entries). Real traffic almost never exceeds
  this; requests that do are rejected rather than silently truncated. No
  allocation in the parse path.
- **Explicit limits** on URI / headers / body. Default limits are conservative;
  override via `ParserLimits`.

## Build

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

## Run

```bash
./build/hpserver
# In another terminal:
curl http://localhost:8080/
curl http://localhost:8080/hello
curl http://localhost:8080/nope     # -> 404
```

## Test

```bash
ctest --test-dir build --output-on-failure
```

## Build options

| Option                  | Default | Description                  |
| ----------------------- | ------- | ---------------------------- |
| `HPSERVER_BUILD_TESTS`  | `ON`    | Build unit tests.            |
| `HPSERVER_ENABLE_ASAN`  | `OFF`   | Enable AddressSanitizer.     |
| `HPSERVER_ENABLE_TSAN`  | `OFF`   | Enable ThreadSanitizer.      |

## License

MIT (TBD).
