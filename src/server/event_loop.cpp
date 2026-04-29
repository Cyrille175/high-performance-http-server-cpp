#include "hpserver/server/event_loop.hpp"

#include <sys/epoll.h>

#include <iostream>
#include <utility>

namespace hpserver::server {

using hpserver::net::Socket;

EventLoop::EventLoop(Socket listener,
                     Connection::Handler handler,
                     hpserver::util::Metrics* metrics)
    : listener_(std::move(listener)),
      handler_(std::move(handler)),
      metrics_(metrics),
      epoll_(256),
      listener_tag_(this) {                       // any non-null distinct ptr
    listener_.setNonBlocking();
    // Listening sockets only need IN. Edge-triggered to match the rest.
    epoll_.add(listener_.fd(), EPOLLIN | EPOLLET, listener_tag_);
}

void EventLoop::run() {
    while (running_.load(std::memory_order_relaxed)) {
        auto events = epoll_.wait(/*timeout_ms=*/500);

        for (auto& ev : events) {
            if (ev.data.ptr == listener_tag_) {
                onListenerReadable();
                continue;
            }
            auto* conn = static_cast<Connection*>(ev.data.ptr);
            if (!conn->onEvent(ev.events)) {
                closeConnection(conn);
            }
        }

        // reap connections that asked to be closed during this tick
        if (!pending_close_.empty()) {
            for (int fd : pending_close_) {
                epoll_.remove(fd);
                conns_.erase(fd);
            }
            pending_close_.clear();
        }
    }
}

void EventLoop::onListenerReadable() {
    // Edge-triggered: accept until EAGAIN. Don't stop early or new clients
    // may sit in the backlog with no event to wake us.
    while (true) {
        Socket client;
        auto status = listener_.acceptNB(client);
        if (status == hpserver::net::IoStatus::WouldBlock) return;
        if (status != hpserver::net::IoStatus::Ok || !client.isValid()) {
            std::cerr << "accept loop hit non-Ok status\n";
            return;
        }

        // Tuning that speaks to recruiters: TCP_NODELAY for low-latency.
        client.setTcpNoDelay();

        int fd = client.fd();
        auto conn = std::make_unique<Connection>(*this, std::move(client), handler_);

        try {
            // EPOLLRDHUP gives us notice when the peer closes its half.
            epoll_.add(fd,
                       EPOLLIN | EPOLLRDHUP | EPOLLET,
                       conn.get());
        } catch (const std::exception& e) {
            std::cerr << "epoll_ctl(ADD) failed: " << e.what() << '\n';
            continue;
        }

        conns_.emplace(fd, std::move(conn));
        recordConnection();
    }
}

void EventLoop::closeConnection(Connection* c) noexcept {
    pending_close_.push_back(c->fd());
}

void EventLoop::recordRequest(int status, std::chrono::nanoseconds dt) noexcept {
    if (metrics_) metrics_->recordRequest(status, dt);
}
void EventLoop::recordConnection() noexcept {
    if (metrics_) metrics_->recordConnection();
}

}  // namespace hpserver::server
