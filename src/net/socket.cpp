#include "hpserver/net/socket.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace hpserver::net {

namespace {

[[noreturn]] void throwErrno(const char* what) {
    throw std::system_error(errno, std::generic_category(), what);
}

}  // namespace

Socket::Socket(int fd) : fd_(fd) {}

Socket::~Socket() { close(); }

Socket::Socket(Socket&& other) noexcept : fd_(other.fd_) { other.fd_ = -1; }

Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
}

void Socket::close() noexcept {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

int Socket::release() noexcept {
    int f = fd_;
    fd_ = -1;
    return f;
}

void Socket::setNonBlocking() const {
    int flags = ::fcntl(fd_, F_GETFL, 0);
    if (flags < 0) throwErrno("fcntl(F_GETFL)");
    if (::fcntl(fd_, F_SETFL, flags | O_NONBLOCK) < 0) throwErrno("fcntl(F_SETFL)");
}

void Socket::setReusePort() const {
    int yes = 1;
    if (::setsockopt(fd_, SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes)) < 0) {
        throwErrno("setsockopt(SO_REUSEPORT)");
    }
}

void Socket::setTcpNoDelay() const {
    int yes = 1;
    // best-effort; not fatal if the kernel refuses
    (void) ::setsockopt(fd_, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
}

Socket Socket::listenTcp(const std::string& host, std::uint16_t port,
                         int backlog, bool nonblock, bool reuse_port) {
    int type = SOCK_STREAM | SOCK_CLOEXEC;
    if (nonblock) type |= SOCK_NONBLOCK;

    int fd = ::socket(AF_INET, type, 0);
    if (fd < 0) throwErrno("socket()");
    Socket sock(fd);

    int yes = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) < 0) {
        throwErrno("setsockopt(SO_REUSEADDR)");
    }
    // SO_REUSEPORT must be set BEFORE bind() to take effect on every
    // listener after the first. Easy mistake to make — ask me how I know.
    if (reuse_port) {
        if (::setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes)) < 0) {
            throwErrno("setsockopt(SO_REUSEPORT)");
        }
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) <= 0) {
        throw std::invalid_argument("invalid host: " + host);
    }
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        throwErrno("bind()");
    }
    if (::listen(fd, backlog) < 0) throwErrno("listen()");

    return sock;
}

// ---------------- blocking API ----------------

Socket Socket::accept() const {
    sockaddr_in client{};
    socklen_t   len = sizeof(client);
    int cfd = ::accept(fd_, reinterpret_cast<sockaddr*>(&client), &len);
    if (cfd < 0) throwErrno("accept()");
    return Socket(cfd);
}

std::size_t Socket::sendAll(const char* data, std::size_t size) const {
    std::size_t total = 0;
    while (total < size) {
        ssize_t n = ::send(fd_, data + total, size - total, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            throwErrno("send()");
        }
        total += static_cast<std::size_t>(n);
    }
    return total;
}

std::size_t Socket::recv(char* buffer, std::size_t size) const {
    while (true) {
        ssize_t n = ::recv(fd_, buffer, size, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            throwErrno("recv()");
        }
        return static_cast<std::size_t>(n);
    }
}

// ---------------- non-blocking API ----------------

IoStatus Socket::acceptNB(Socket& out_client) const noexcept {
    sockaddr_in client{};
    socklen_t   len = sizeof(client);
    int cfd = ::accept4(fd_, reinterpret_cast<sockaddr*>(&client), &len,
                        SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (cfd >= 0) {
        out_client = Socket(cfd);
        return IoStatus::Ok;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) return IoStatus::WouldBlock;
    if (errno == EINTR  || errno == ECONNABORTED) return IoStatus::WouldBlock;
    return IoStatus::Error;
}

IoResult Socket::recvNB(char* buffer, std::size_t size) const noexcept {
    while (true) {
        ssize_t n = ::recv(fd_, buffer, size, 0);
        if (n > 0)  return {IoStatus::Ok,         static_cast<std::size_t>(n)};
        if (n == 0) return {IoStatus::Closed,     0};
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK)
                    return {IoStatus::WouldBlock, 0};
        return       {IoStatus::Error,            0};
    }
}

IoResult Socket::sendNB(const char* data, std::size_t size) const noexcept {
    while (true) {
        ssize_t n = ::send(fd_, data, size, MSG_NOSIGNAL);
        if (n >= 0)             return {IoStatus::Ok,         static_cast<std::size_t>(n)};
        if (errno == EINTR)     continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK)
                                return {IoStatus::WouldBlock, 0};
        if (errno == EPIPE || errno == ECONNRESET)
                                return {IoStatus::Closed,     0};
        return                  {IoStatus::Error,             0};
    }
}

}  // namespace hpserver::net
