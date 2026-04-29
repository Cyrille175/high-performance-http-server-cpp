#include "hpserver/net/epoll.hpp"

#include <unistd.h>

#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace hpserver::net {

Epoll::Epoll(int cap) : buf_(static_cast<std::size_t>(cap > 0 ? cap : 1)) {
    epfd_ = ::epoll_create1(EPOLL_CLOEXEC);
    if (epfd_ < 0) {
        throw std::system_error(errno, std::generic_category(), "epoll_create1");
    }
}

Epoll::~Epoll() {
    if (epfd_ >= 0) ::close(epfd_);
}

Epoll::Epoll(Epoll&& other) noexcept
    : epfd_(other.epfd_), buf_(std::move(other.buf_)) {
    other.epfd_ = -1;
}

Epoll& Epoll::operator=(Epoll&& other) noexcept {
    if (this != &other) {
        if (epfd_ >= 0) ::close(epfd_);
        epfd_ = std::exchange(other.epfd_, -1);
        buf_  = std::move(other.buf_);
    }
    return *this;
}

void Epoll::add(int fd, std::uint32_t events, void* data_ptr) {
    epoll_event ev{};
    ev.events   = events;
    ev.data.ptr = data_ptr;
    if (::epoll_ctl(epfd_, EPOLL_CTL_ADD, fd, &ev) < 0) {
        throw std::system_error(errno, std::generic_category(), "epoll_ctl(ADD)");
    }
}

void Epoll::mod(int fd, std::uint32_t events, void* data_ptr) {
    epoll_event ev{};
    ev.events   = events;
    ev.data.ptr = data_ptr;
    if (::epoll_ctl(epfd_, EPOLL_CTL_MOD, fd, &ev) < 0) {
        throw std::system_error(errno, std::generic_category(), "epoll_ctl(MOD)");
    }
}

bool Epoll::remove(int fd) noexcept {
    if (::epoll_ctl(epfd_, EPOLL_CTL_DEL, fd, nullptr) < 0) {
        return errno == ENOENT;
    }
    return true;
}

std::span<epoll_event> Epoll::wait(int timeout_ms) noexcept {
    while (true) {
        int n = ::epoll_wait(epfd_, buf_.data(),
                             static_cast<int>(buf_.size()), timeout_ms);
        if (n >= 0) {
            return std::span<epoll_event>(buf_.data(), static_cast<std::size_t>(n));
        }
        if (errno == EINTR) continue;     // signal — just retry
        return {};                         // hard error; caller should bail
    }
}

}  // namespace hpserver::net
