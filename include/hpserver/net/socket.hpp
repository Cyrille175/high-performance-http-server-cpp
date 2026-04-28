#pragma once

#include <cstdint>
#include <string>

namespace hpserver::net {

/// RAII wrapper around a POSIX socket file descriptor.
///
/// This is intentionally minimal for now. We will extend it with
/// non-blocking mode, epoll registration and zero-copy helpers later.
class Socket {
public:
    Socket() = default;
    explicit Socket(int fd);
    ~Socket();

    // Non-copyable, movable.
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&& other) noexcept;
    Socket& operator=(Socket&& other) noexcept;

    /// Create a TCP listening socket bound to (host, port).
    /// Throws std::system_error on failure.
    static Socket listenTcp(const std::string& host, std::uint16_t port, int backlog = 128);

    /// Accept a new client connection. Blocking call for now.
    Socket accept() const;

    /// Send all bytes of `data`. Returns total bytes sent.
    std::size_t sendAll(const char* data, std::size_t size) const;

    /// Receive up to `size` bytes into `buffer`. Returns bytes read (0 = peer closed).
    std::size_t recv(char* buffer, std::size_t size) const;

    [[nodiscard]] int fd() const noexcept { return fd_; }
    [[nodiscard]] bool isValid() const noexcept { return fd_ >= 0; }

    void close() noexcept;

private:
    int fd_ = -1;
};

}  // namespace hpserver::net
