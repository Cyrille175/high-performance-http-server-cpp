#include "hpserver/server/connection.hpp"

#include "hpserver/server/event_loop.hpp"

namespace hpserver::server {

using hpserver::net::Socket;

namespace {

constexpr std::size_t kReadChunk     = 4096;
constexpr std::size_t kInBufHardCap  = 1 * 1024 * 1024;   // safety net

}  // namespace

Connection::Connection(EventLoop& loop, Socket sock, Handler handler)
    : loop_(loop),
      sock_(std::move(sock)),
      handler_(std::move(handler)) {
    in_buf_.reserve(8 * 1024);
    out_buf_.reserve(8 * 1024);
}

bool Connection::onEvent(std::uint32_t events) noexcept {
    // EPOLLERR and EPOLLHUP can come without RDHUP — treat as terminal but
    // still drain reads first so we don't drop a half-complete request.
    if (events & (EPOLLIN | EPOLLRDHUP | EPOLLERR | EPOLLHUP)) {
        if (!drainReads()) return false;
    }
    if (events & EPOLLOUT) {
        if (!drainWrites()) return false;
    }
    return !closed_;
}

// We're edge-triggered, so we MUST keep reading until EAGAIN, otherwise
// epoll won't fire again until new bytes arrive (and there might already
// be unread bytes sitting in the kernel buffer right now).
bool Connection::drainReads() noexcept {
    while (true) {
        char tmp[kReadChunk];
        auto r = sock_.recvNB(tmp, sizeof(tmp));

        if (r.status == hpserver::net::IoStatus::Ok) {
            if (in_buf_.size() + r.bytes > kInBufHardCap) {
                // pathological client; drop them
                return false;
            }
            in_buf_.append(tmp, r.bytes);

            // try to advance the parser as far as the buffer allows
            for (;;) {
                http::Request   req;
                std::size_t     consumed = 0;
                markRequestStart();
                auto pstatus = parser_.feed(in_buf_.data(), in_buf_.size(),
                                            req, consumed);

                if (pstatus == http::ParseStatus::NeedMore) break;

                if (pstatus != http::ParseStatus::Done) {
                    // malformed — single 400 then close
                    http::Response bad(400);
                    bad.setBody("bad request\n").setKeepAlive(false);
                    auto wire = bad.serialize();
                    out_buf_.append(wire);
                    last_status_  = 400;
                    last_latency_ = std::chrono::steady_clock::now() - req_start_;
                    loop_.recordRequest(400, last_latency_);
                    want_close_after_flush_ = true;
                    return drainWrites();
                }

                // happy path: hand to user handler, queue response.
                http::Response resp = handler_(req);
                bool ka = req.wantsKeepAlive() && !want_close_after_flush_;
                resp.setKeepAlive(ka);
                auto wire = resp.serialize();
                out_buf_.append(wire);

                last_status_  = resp.status();
                last_latency_ = std::chrono::steady_clock::now() - req_start_;
                loop_.recordRequest(last_status_, last_latency_);

                if (!ka) want_close_after_flush_ = true;

                in_buf_.erase(0, consumed);
                parser_.reset();
                if (in_buf_.empty()) break;
            }
            continue;       // try another recv
        }

        if (r.status == hpserver::net::IoStatus::WouldBlock) break;
        if (r.status == hpserver::net::IoStatus::Closed) {
            // Peer closed — flush whatever we already prepared, then go.
            want_close_after_flush_ = true;
            break;
        }
        // hard error
        return false;
    }

    return drainWrites();
}

bool Connection::drainWrites() noexcept {
    while (out_off_ < out_buf_.size()) {
        std::size_t remaining = out_buf_.size() - out_off_;
        auto w = sock_.sendNB(out_buf_.data() + out_off_, remaining);
        if (w.status == hpserver::net::IoStatus::Ok) {
            out_off_ += w.bytes;
            continue;
        }
        if (w.status == hpserver::net::IoStatus::WouldBlock) {
            // socket buffer full; for now we let the next EPOLLIN tick
            // retry. TODO: register EPOLLOUT on demand once we hit load.
            return true;
        }
        return false;       // closed or error
    }

    // fully flushed
    out_buf_.clear();
    out_off_ = 0;

    if (want_close_after_flush_) {
        closed_ = true;
        return false;
    }
    return true;
}

}  // namespace hpserver::server
