#pragma once

#include <cstdint>
#include <string>

namespace hpserver::net {

// Pulled out of Socket so internal struct members can hold a Socket by value
// without running into "incomplete type" issues during class definition.
enum class IoStatus : std::uint8_t {
    Ok,         // bytes count is meaningful
    WouldBlock, // EAGAIN / EWOULDBLOCK — try again later
    Closed,     // peer closed (recv returned 0)
    Error,      // hard error; close the connection
};

struct IoResult {
    IoStatus    status;
    std::size_t bytes;     // valid when status == Ok
};

// RAII wrapper around a POSIX socket fd.
//
// The blocking variants (recv/sendAll/accept) keep their old throw-on-error
// semantics — fine for setup paths and for tests.
//
// For the event loop, use the *NB variants below: they don't throw on
// EAGAIN/EWOULDBLOCK, they just return a status. Keeping exceptions out of
// the per-event hot path is one of the main reasons epoll wins.
class Socket {
public:
    Socket() = default;
    explicit Socket(int fd);
    ~Socket();

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&& other) noexcept;
    Socket& operator=(Socket&& other) noexcept;

    /// Listening socket. `nonblock=true` sets O_NONBLOCK on the fd so
    /// accept() returns EAGAIN instead of blocking when nothing's pending.
    /// `reuse_port=true` enables SO_REUSEPORT so multiple listeners can
    /// bind the same (host,port) and have the kernel load-balance across
    /// them — this is how the worker pool gets parallelism with no
    /// central acceptor thread.
    static Socket listenTcp(const std::string& host, std::uint16_t port,
                            int backlog = 512, bool nonblock = false,
                            bool reuse_port = false);

    // ------- blocking API (used by tests and demos) -------
    Socket           accept() const;
    std::size_t      sendAll(const char* data, std::size_t size) const;
    std::size_t      recv(char* buffer, std::size_t size) const;

    // ------- non-blocking API (used by the event loop) -------
    [[nodiscard]] IoResult recvNB(char* buffer, std::size_t size) const noexcept;
    [[nodiscard]] IoResult sendNB(const char* data, std::size_t size) const noexcept;

    // Accept on a non-blocking listener. On Ok, `out_client` becomes valid
    // (already non-blocking thanks to accept4(SOCK_NONBLOCK)).
    // On WouldBlock or Error, `out_client` is left in default state.
    [[nodiscard]] IoStatus acceptNB(Socket& out_client) const noexcept;

    // ------- common helpers -------
    void setNonBlocking() const;
    void setReusePort()   const;        // SO_REUSEPORT for the worker pool
    void setTcpNoDelay()  const;        // disable Nagle for low-latency replies

    [[nodiscard]] int  fd()      const noexcept { return fd_; }
    [[nodiscard]] bool isValid() const noexcept { return fd_ >= 0; }

    void                close()    noexcept;
    [[nodiscard]] int   release()  noexcept;

private:
    int fd_ = -1;
};

}  // namespace hpserver::net
