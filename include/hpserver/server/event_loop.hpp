#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>

#include "hpserver/net/epoll.hpp"
#include "hpserver/net/socket.hpp"
#include "hpserver/server/connection.hpp"
#include "hpserver/util/metrics.hpp"

namespace hpserver::server {

// Single-threaded event-driven server. The accept fd and every connection
// are registered with the same Epoll, in edge-triggered mode. run() blocks
// until stop() flips the running flag (typically from a signal handler).
//
// Concurrency comes later by spinning N of these in N threads, each with
// its own listening socket sharing a port via SO_REUSEPORT.
class EventLoop {
public:
    EventLoop(hpserver::net::Socket listener,
              Connection::Handler handler,
              hpserver::util::Metrics* metrics = nullptr);

    void run();
    void stop() noexcept { running_.store(false, std::memory_order_relaxed); }

    // Called by Connection when it's done — schedules removal from the loop.
    void closeConnection(Connection* c) noexcept;

    // Called by Connection after dispatching, to feed the metrics module.
    void recordRequest(int status, std::chrono::nanoseconds dt) noexcept;
    void recordConnection() noexcept;

private:
    void onListenerReadable();

    hpserver::net::Socket             listener_;
    Connection::Handler               handler_;
    hpserver::util::Metrics*          metrics_;
    hpserver::net::Epoll              epoll_;

    // own all Connection objects; key is the raw fd because that's what
    // epoll gives us back on EPOLLERR/HUP edge cases.
    std::unordered_map<int, std::unique_ptr<Connection>> conns_;

    // closed during a tick; reaped after we finish processing the tick to
    // avoid use-after-free when an event for the same fd is later in the
    // batch. Cleared at the end of each tick.
    std::vector<int>                  pending_close_;

    std::atomic<bool>                 running_{true};

    // Sentinel used as the data pointer for the listener so we can tell
    // listener events apart from connection events without a hashmap lookup.
    void*                             listener_tag_;
};

}  // namespace hpserver::server
