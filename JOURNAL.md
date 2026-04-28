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

### Next
- Real HTTP/1.1 parser, basic routing, keep-alive.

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
- `ParserLimits` so URI / headers / body bounds are overridable.
- 18 parser tests, including incremental feeding, malformed input, oversized
  request line, oversized body, pipelined requests, lowercase methods,
  bogus version strings, control chars in URIs.
- `main.cpp` rewritten: parse → route → respond → keep-alive loop.

### Learned
- HTTP/1.1 has a *lot* of small "tolerate this, but reject that" rules. Built
  the parser strict by default, then added the few tolerances RFC 9112 §2.2
  recommends ("SHOULD ignore at least one empty line received prior to the
  request-line").
- `std::charconv` is the cleanest way to parse numeric headers without
  allocation, but I ended up rolling my own `parseContentLength` for the
  overflow guard and to reject leading '+' / spaces.
- A 14-state switch reads better than splitting each state into a function:
  the transitions ARE the structure, fragmenting them obscures the flow.
  Tried both, kept the big switch.

### Pitfalls hit
- First parser draft had `string_view` fields whose underlying `std::string`
  buffer got resized between parses. ASan caught it instantly. Fix was to
  document that the buffer must outlive the Request, and to always reset()
  before reusing the parser.
- Forgot that header names are case-insensitive; first version of `header()`
  used naive equality. Caught by a test where I lowercased "host".

### Open / TODO
- `Transfer-Encoding: chunked` is rejected for now. Need to implement before
  trusting any real client. Plan: separate sub-state machine for the chunk
  decoder, reuse the same buffer.
- A real `Router` with path params (`/users/:id`) — currently a hardcoded
  if/else chain. Plan: trie on path segments. Will do once we have a few
  more endpoints to motivate it.
- Response side is still string concatenation. Will move to an iovec-based
  response with `writev` once we go non-blocking.

### Next
- Migrate to non-blocking I/O + epoll edge-triggered (week 2).
