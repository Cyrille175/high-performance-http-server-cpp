#pragma once

#include <sys/epoll.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace hpserver::net {

// Thin RAII wrapper over epoll_create1/ctl/wait. We expose just enough to
// register fds with edge-triggered semantics — the rest is intentionally
// not abstracted, because every layer of indirection on the event path
// costs latency.
//
// Edge-triggered (EPOLLET) means: epoll fires once when the fd becomes
// ready, and won't fire again until the readiness state *changes*. The
// caller MUST drain the fd until it returns EAGAIN, otherwise events get
// stuck. Worth the discipline — ET avoids a wakeup per syscall on busy
// connections, which is a huge win at scale.
class Epoll {
public:
    // `cap` sizes the wait buffer. Pick something larger than your
    // steady-state event count so a single epoll_wait drains a full cycle.
    explicit Epoll(int cap = 256);
    ~Epoll();

    Epoll(const Epoll&) = delete;
    Epoll& operator=(const Epoll&) = delete;
    Epoll(Epoll&&) noexcept;
    Epoll& operator=(Epoll&&) noexcept;

    // Register fd with the given epoll event mask. `data_ptr` is what we
    // get back in the event — typically a pointer to a Connection.
    // Throws on failure (registration is a setup-time operation).
    void add(int fd, std::uint32_t events, void* data_ptr);
    void mod(int fd, std::uint32_t events, void* data_ptr);

    // Returns true if removal succeeded; false on ENOENT (fd already gone,
    // which can happen during tear-down races).
    bool remove(int fd) noexcept;

    // Wait at most `timeout_ms` milliseconds. -1 means "indefinitely".
    // Returns a span over the internal events buffer; valid until next wait().
    [[nodiscard]] std::span<epoll_event> wait(int timeout_ms = -1) noexcept;

    [[nodiscard]] int fd() const noexcept { return epfd_; }

private:
    int                      epfd_ = -1;
    std::vector<epoll_event> buf_;
};

}  // namespace hpserver::net
