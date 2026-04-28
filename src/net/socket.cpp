#include "hpserver/net/socket.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace hpserver::net {

namespace {

void throwErrno(const char* what) {
    throw std::system_error(errno, std::generic_category(), what);
}

}  // namespace

Socket::Socket(int fd) : fd_(fd) {}

Socket::~Socket() {
    close();
}

Socket::Socket(Socket&& other) noexcept : fd_(other.fd_) {
    other.fd_ = -1;
}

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

Socket Socket::listenTcp(const std::string& host, std::uint16_t port, int backlog) {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        throwErrno("socket()");
    }
    Socket sock(fd);

    int yes = 1;
    if (::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) < 0) {
        throwErrno("setsockopt(SO_REUSEADDR)");
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) <= 0) {
        throw std::invalid_argument("invalid host: " + host);
    }

    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        throwErrno("bind()");
    }

    if (::listen(fd, backlog) < 0) {
        throwErrno("listen()");
    }

    return sock;
}

Socket Socket::accept() const {
    sockaddr_in client{};
    socklen_t len = sizeof(client);
    int client_fd = ::accept(fd_, reinterpret_cast<sockaddr*>(&client), &len);
    if (client_fd < 0) {
        throwErrno("accept()");
    }
    return Socket(client_fd);
}

std::size_t Socket::sendAll(const char* data, std::size_t size) const {
    std::size_t total = 0;
    while (total < size) {
        ssize_t n = ::send(fd_, data + total, size - total, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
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
            if (errno == EINTR) {
                continue;
            }
            throwErrno("recv()");
        }
        return static_cast<std::size_t>(n);
    }
}

}  // namespace hpserver::net
