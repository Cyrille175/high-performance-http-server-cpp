#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>

#include "hpserver/http/parser.hpp"
#include "hpserver/http/request.hpp"
#include "hpserver/http/response.hpp"
#include "hpserver/net/socket.hpp"

namespace hpserver::server {

class EventLoop;  // fwd

// Per-client state. Lives across many epoll events: we may need 5 reads
// before we have a full request, then 2 writes to flush the response.
//
// Allocated on the heap and stored as the epoll event data pointer, so
// every event arrives with O(1) access to its connection's state.
class Connection {
public:
    using Handler = std::function<http::Response(const http::Request&)>;

    Connection(EventLoop& loop, hpserver::net::Socket sock, Handler handler);

    // Called by the EventLoop when our fd is signaled by epoll.
    // events is the raw EPOLL* mask. Returns false if the connection
    // is done (peer closed, error, or chosen close after response).
    [[nodiscard]] bool onEvent(std::uint32_t events) noexcept;

    [[nodiscard]] int fd() const noexcept { return sock_.fd(); }

    // Called by the loop when it's time to start tracking RTT.
    void markRequestStart() noexcept {
        req_start_ = std::chrono::steady_clock::now();
    }

    // Used by the loop to record latency for the request that just finished.
    [[nodiscard]] std::chrono::nanoseconds lastLatency() const noexcept {
        return last_latency_;
    }
    [[nodiscard]] int  lastStatus() const noexcept { return last_status_; }

private:
    bool drainReads() noexcept;
    bool drainWrites() noexcept;
    bool dispatchOne(std::size_t consumed) noexcept;
    void closeKeepAliveOrShutdown() noexcept;

    EventLoop&            loop_;
    hpserver::net::Socket sock_;
    Handler               handler_;

    http::Parser          parser_;
    std::string           in_buf_;
    std::string           out_buf_;
    std::size_t           out_off_ = 0;     // bytes already sent from out_buf_

    bool                  want_close_after_flush_ = false;
    bool                  closed_                  = false;

    // for metrics
    std::chrono::steady_clock::time_point req_start_;
    std::chrono::nanoseconds              last_latency_{0};
    int                                   last_status_  = 0;
};

}  // namespace hpserver::server
