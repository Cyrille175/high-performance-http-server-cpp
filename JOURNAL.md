# Work Journal — hpserver

A daily log: what I did, what I learned, what I'd do differently.
This is the file the README will quote from at the end of the project.

---

## 2026-04-28 — Day 1

### Goal
Set up the project skeleton: CMake, CI, .gitignore, first listening socket.

### Done
- Project structure created.
- CMake with C++20, warnings, sanitizer options.
- `Socket` RAII wrapper (listen, accept, send, recv).
- "Hello world" HTTP server (fixed response, blocking accept).
- GoogleTest integrated, first 3 unit tests green.
- GitHub Actions CI (gcc + clang, Debug + Release, ASan job).

### Learned
- `SO_REUSEADDR` lets us restart the server quickly without `TIME_WAIT` issues.
- Passing port `0` to `bind()` makes the kernel pick an ephemeral port — handy for tests.

---

## 2026-04-29 — Day 2-3

### Goal
Replace the fixed "Hello, world!" with a real HTTP/1.1 state-machine parser
and route a few endpoints.

### Done
- `Method` enum + manual lookup (no map for 8 entries).
- `Request` aggregate with `string_view` fields and a fixed array of 32 headers.
- `Parser` class: 14-state machine, byte-by-byte feedable, no allocations.
- `ParseStatus { Done, NeedMore, Error, TooLarge }` — caller branches on enum,
  no exceptions on the hot path.
- 18 parser tests, including incremental feeding, malformed input, oversized
  inputs, pipelined requests.

### Learned
- HTTP/1.1 has a *lot* of small "tolerate this, but reject that" rules.
- A 14-state switch reads better than splitting each state into a function:
  the transitions ARE the structure, fragmenting them obscures the flow.

---

## 2026-04-30 — Day 4

### Goal
Make the project visually impressive without compromising the systems angle.
Add live metrics + an embedded HTML dashboard.

### Done
- `Response` builder, `Metrics` (atomic counters + 1k-sample latency ring).
- `/api/stats` JSON, `/metrics` Prometheus, embedded HTML dashboard.
- Python embedder bakes assets into a generated header.

### Numbers (single-thread blocking, idle laptop)
- min: ~31 µs · p50: ~60 µs · p99: ~200 µs

### Side-project planned (post week 4)
**hpserver-aiops** — separate repo, Python + Anthropic API:
scrape `/metrics`, detect anomalies, ask Claude for natural-language incident
summaries, post to a Slack/Discord webhook. Keeps the C++ core pure.

---

## 2026-05-01 — Day 5-6

### Goal
Migrate from a 1-client-at-a-time blocking server to an event-driven,
non-blocking, edge-triggered epoll loop. No behaviour change — same
endpoints, same parser, same metrics — just architecture.

### Done
- `Socket` enriched: `recvNB`, `sendNB`, `acceptNB` returning `IoStatus`
  (Ok / WouldBlock / Closed / Error). No exceptions on the event path.
- `accept4(SOCK_NONBLOCK | SOCK_CLOEXEC)` to avoid the racy
  accept→fcntl two-step.
- `Epoll` RAII wrapper around `epoll_create1` / `_ctl` / `_wait`.
- `Connection` class: per-client state (parser, in_buf, out_buf,
  out_off, want_close_after_flush). Drains reads until EAGAIN
  (mandatory for edge-triggered) and writes whatever it accumulated.
- `EventLoop`: one Epoll, one accept fd, N Connections owned via
  unique_ptr in a flat hashmap keyed by fd.
- `EPOLLET` everywhere, `EPOLLRDHUP` on connections so peer half-close
  is a notification rather than a stuck recv.
- `TCP_NODELAY` on accepted sockets — every reply leaves the box in
  one packet. Cheap and visible in tail latency.
- `MSG_NOSIGNAL` on sends + `SIGPIPE` ignored — peer disappearing
  becomes EPIPE return code instead of killing the process.

### Numbers (single-thread, same laptop, 200-request burst)
- min: 2 µs · p50: 4 µs · p99: 10 µs · max: 16 µs

That's a 15-20× drop in p99 latency vs the v3 blocking server. The win
isn't from doing less work — it's from never going through the kernel's
"put thread to sleep / wake it up" round trip on a hot connection.

### Pitfalls hit
- First version of the non-blocking API had `acceptNB` return
  `std::optional<Socket>` as a struct member of an inner class. GCC 13
  rejected it: `optional<T>` requires T to be complete, but T was the
  enclosing class. Fixed by pulling `IoStatus` / `IoResult` to the
  namespace level and making `acceptNB` an out-parameter signature.
  Lesson: nested types depending on the enclosing class come back to
  bite you. Pull them out by default.
- Edge-triggered's drain-until-EAGAIN rule is unforgiving. First test
  drop'd half the requests because I broke out of the recv loop on the
  first batch. Once the loop was correct, throughput stabilised.
- `recvNB` returning `Closed` when the buffer still has half a request
  used to drop that half. Fix: set `want_close_after_flush_` and let
  the parser try the buffer one more time before tearing down.

### Open / TODO
- `EPOLLOUT` registration is opportunistic right now: I let the next
  EPOLLIN tick retry a partial send. Fine on a low-load laptop, will
  matter under real load — wire up dynamic mod() to add EPOLLOUT when
  out_buf_ has bytes pending and clear it once flushed.
- Single thread. Adding the worker pool with `SO_REUSEPORT` is the
  next deliverable; the loop is intentionally written so a thread
  takes a listener and its own Epoll, no shared state.

### Next
- Day 7-8: thread pool, SO_REUSEPORT distribution, CPU affinity per
  worker. Then wrk2 benchmarks vs nginx.

---

## 2026-05-02 — Day 7

### Goal
Lift the single-thread limit. The v4 EventLoop was deliberately written
"shared-nothing-ready" so each thread can take a listener and an Epoll
of its own. Today: spin N of those.

### Done
- `Worker` class — owns its own listening socket (with `SO_REUSEPORT`),
  its own EventLoop, and the std::thread it runs on. Optional
  `pthread_setaffinity_np` to pin to a specific core.
- `ThreadPool` — config struct (host, port, num_workers, pin_cpus,
  handler, metrics), spins `Worker`s, joins them on shutdown.
- `Socket::listenTcp` enriched with a `reuse_port` flag, set
  **before** bind() (mistake to make once, never twice).
- `main.cpp` — CLI parsing for `--threads`, `--pin`, `--port`, `--host`.

### Why SO_REUSEPORT and not a central acceptor
Two reasons. (1) The kernel's load-balancer is faster than anything we
could write in user space — it hashes the (src,sport,dst,dport) tuple
and picks a listener; no syscall, no lock. (2) Shared-nothing means
zero contention on the hot path. The only thing crossing thread
boundaries is the atomic counters in `Metrics`, and those are
relaxed-load on read.

### Numbers (4 workers, idle laptop, 500 concurrent reqs via xargs -P 16)
- min: 1 µs · p50: 3 µs · p99: 5 µs · max: 13 µs

p99 is actually *better* under concurrency than under single-client load
in v4 (10 µs → 5 µs) — the kernel keeps each worker's connections warm
on its own runqueue, so cache locality goes up.

### Pitfalls hit
- First version called `setReusePort()` *after* `listenTcp()`, which
  works for the first listener (it's the only bound socket on that port)
  but the second one's `bind()` fails with EADDRINUSE because it doesn't
  know yet that port-sharing is allowed. SO_REUSEPORT is one of those
  options that has to be set before bind(). Pulled it into `listenTcp`
  itself.
- `Worker::stop()` initially raced with `threadMain` constructing the
  EventLoop. Fixed by storing the loop pointer in an `atomic<EventLoop*>`
  and acquire-loading it in stop() — null means "thread hasn't reached
  run() yet, will exit on its own".

### Open / TODO
- Right now the `Metrics` instance is global and shared across workers.
  That's fine for low contention but we should at minimum cache-line
  align it. Better: per-worker metrics that get summed on snapshot.
  Will revisit when benchmarks call for it.
- `--pin` works on bare metal but is silently denied inside containers.
  We log a warning rather than fail; might be worth a flag to fail
  hard for production deployments.

### Next
- Day B (next session): replace the percentile ring with a real
  HdrHistogram. Then Day C: built-in benchmark mode.
