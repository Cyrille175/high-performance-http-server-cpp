#pragma once

#include <atomic>
#include <cstdint>
#include <thread>

#include "hpserver/server/connection.hpp"
#include "hpserver/server/event_loop.hpp"
#include "hpserver/util/metrics.hpp"

namespace hpserver::server {

// One Worker owns: a listening socket bound with SO_REUSEPORT, an EventLoop,
// and the thread it runs on. Workers share nothing except the Metrics
// pointer (atomic-only inside Metrics) and the shared shutdown flag.
//
// The kernel does the load-balancing for us via SO_REUSEPORT: it hashes the
// incoming 4-tuple and picks one of the listeners. No central acceptor.
class Worker {
public:
    Worker(int             id,
           std::uint16_t   port,
           const std::string& host,
           Connection::Handler handler,
           hpserver::util::Metrics* metrics,
           int             pin_cpu = -1);   // -1 = don't pin

    ~Worker();

    Worker(const Worker&)            = delete;
    Worker& operator=(const Worker&) = delete;
    Worker(Worker&&)                 = delete;
    Worker& operator=(Worker&&)      = delete;

    void start();
    void stop()  noexcept;
    void join();

    [[nodiscard]] int id() const noexcept { return id_; }

private:
    void threadMain();

    int                       id_;
    std::uint16_t             port_;
    std::string               host_;
    Connection::Handler       handler_;
    hpserver::util::Metrics*  metrics_;
    int                       pin_cpu_;

    std::thread               thread_;
    std::atomic<EventLoop*>   loop_{nullptr};   // visible to stop() before run() starts
};

}  // namespace hpserver::server
