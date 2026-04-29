#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "hpserver/server/connection.hpp"
#include "hpserver/server/worker.hpp"
#include "hpserver/util/metrics.hpp"

namespace hpserver::server {

// Spins up N independent Workers. Doesn't dispatch anything itself —
// the kernel does that via SO_REUSEPORT. The pool just owns the threads
// and coordinates startup/shutdown.
class ThreadPool {
public:
    struct Config {
        std::string                 host          = "0.0.0.0";
        std::uint16_t               port          = 8080;
        int                         num_workers   = 1;
        bool                        pin_cpus      = false;
        Connection::Handler         handler;
        hpserver::util::Metrics*    metrics       = nullptr;
    };

    explicit ThreadPool(Config cfg);

    void start();
    void stop()  noexcept;
    void join();

    [[nodiscard]] int size() const noexcept { return static_cast<int>(workers_.size()); }

private:
    Config                                cfg_;
    std::vector<std::unique_ptr<Worker>>  workers_;
};

}  // namespace hpserver::server
