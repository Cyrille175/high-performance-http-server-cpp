# hpserver

A from-scratch HTTP/1.1 server in **C++20**, built to learn how web servers
work at the syscall level — and to optimise for **tail latency**, not just
throughput.

[![CI](https://github.com/Cyrille175/high-performance-http-server-cpp/actions/workflows/ci.yml/badge.svg)](https://github.com/Cyrille175/high-performance-http-server-cpp/actions)
&nbsp;![C++20](https://img.shields.io/badge/C%2B%2B-20-1f6feb?logo=cplusplus&logoColor=white)
&nbsp;![License: MIT](https://img.shields.io/badge/license-MIT-d4a14a)
&nbsp;![Status: WIP](https://img.shields.io/badge/status-work%20in%20progress-d4a14a)

> Single dependency: a Linux kernel.

---

## What it is

A working HTTP/1.1 server with a hand-written, zero-copy state-machine
parser, configurable security limits, keep-alive, request pipelining,
live metrics (JSON + Prometheus), and an embedded HTML dashboard that
reads its own `/api/stats` endpoint.

```
$ ./build/hpserver
hpserver on http://localhost:8080
  GET /           live dashboard (HTML)
  GET /api/stats  metrics as JSON
  GET /metrics    metrics as Prometheus exposition
  GET /hello      plain text demo
  GET /goodbye    plain text demo
```

Open `http://localhost:8080/` in a browser to see the live dashboard.

## Why

Most "build a web server" tutorials stop at `accept()` + `recv()` +
`printf` and call it a day. This project goes further: a real protocol
parser, real measurements, real concurrency primitives. The endgame is
to compare against `nginx` on the same box and explain the gap with
flame graphs.

## Design highlights

A few non-obvious choices, in case anyone reads the source.

- **State-machine HTTP parser** rather than regex or a generated parser.
  The parser is incremental — it can be fed one byte at a time, which
  is what the upcoming non-blocking event loop will need.
- **Zero allocation in the parse path.** Header names and values are
  `std::string_view`s into the original buffer; the parser keeps a
  fixed array of 32 header slots. Anything beyond that is rejected,
  not silently truncated.
- **No exceptions on the hot path.** The parser returns a
  `ParseStatus { Done, NeedMore, Error, TooLarge }`. Exceptions are
  fine for setup errors (bind failures, etc.) but unpredictable for
  per-request latency.
- **Explicit security limits** on URI / headers / body, configurable
  via `ParserLimits`. Defaults are conservative.
- **Self-contained binary.** A small Python script embeds
  `assets/homepage.html` into a generated header at build time, so the
  executable ships its dashboard with no static directory at runtime.

## Architecture (current)

```
                      ┌─────────────────────────┐
   incoming SYNs ────▶│ kernel SO_REUSEPORT     │  hashes (sip,sport,dip,dport)
                      │ load-balancer           │  → picks one listener
                      └────┬───────┬───────┬────┘
                           │       │       │
                  ┌────────▼─┐  ┌──▼─────┐ │   ...one Worker per CPU core...
                  │ Worker 0 │  │Worker 1│ │
                  │  Epoll   │  │ Epoll  │ │   Each worker:
                  │  Conns   │  │ Conns  │ │   - own listener (SO_REUSEPORT)
                  └────┬─────┘  └────┬───┘ │   - own Epoll (edge-triggered)
                       │             │     │   - own Connection map
                  Parser+Router    Parser+Router │   - pinned to a CPU core (--pin)
                       │             │     │   - shares only Metrics (atomic)
                       └──────┬──────┘     │
                              ▼            │
                      ┌──────────────┐     │
                      │   Metrics    │ ◀───┘
                      │ atomic only  │
                      └──────────────┘
```

The kernel does the load-balancing for free: no central acceptor, no
inter-thread queues, no shared connection map. The only memory crossing
thread boundaries is the metrics counters, which are atomic and read
relaxedly. That's the **shared-nothing** design, the same shape nginx
and envoy use.

## Build

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

## Run

```bash
./build/hpserver                    # auto-detect CPU count
./build/hpserver --threads 4        # 4 workers
./build/hpserver --threads 4 --pin  # pin each worker to a CPU core
./build/hpserver --help             # see all options
```

Then in another terminal:

```bash
curl http://localhost:8080/hello
curl http://localhost:8080/api/stats
curl http://localhost:8080/metrics
```

Or open the dashboard at `http://localhost:8080/`.

## Test

```bash
ctest --test-dir build --output-on-failure
```

The parser test suite covers minimal happy paths, byte-by-byte
incremental feeding, malformed input (lowercase methods, bogus
versions, control chars in URIs), oversized inputs (URI / header /
body), and HTTP pipelining.

## Build options

| Option                  | Default | Description                  |
| ----------------------- | ------- | ---------------------------- |
| `HPSERVER_BUILD_TESTS`  | `ON`    | Build unit tests.            |
| `HPSERVER_ENABLE_ASAN`  | `OFF`   | AddressSanitizer.            |
| `HPSERVER_ENABLE_TSAN`  | `OFF`   | ThreadSanitizer.             |

## Roadmap

- [x] **Week 1** — project setup, CMake, CI, listening socket.
- [x] **Week 1** — HTTP/1.1 state-machine parser, routing, keep-alive.
- [x] **Week 1** — live metrics, embedded dashboard, Prometheus endpoint.
- [x] **Week 2** — edge-triggered `epoll`, single-threaded reactor.
- [x] **Week 2** — multi-worker thread pool with `SO_REUSEPORT` and CPU pinning.
- [ ] **Week 3** — HdrHistogram-style latency tracker, built-in `--bench` mode, `sendfile()`.
- [ ] **Week 4** — benchmarks vs `nginx` with `wrk2`, flame graphs, latency percentile charts.

## Project layout

```
hpserver/
├── assets/        # homepage.html — embedded into the binary
├── include/hpserver/
│   ├── http/      # Method, Request, Parser, Response
│   ├── net/       # Socket
│   └── util/      # Metrics
├── src/           # implementations
├── tests/         # GoogleTest suites
├── scripts/       # embed_assets.py
└── docs/          # design notes
```

## License

MIT.
