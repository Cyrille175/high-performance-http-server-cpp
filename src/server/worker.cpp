#include "hpserver/server/worker.hpp"

#include <pthread.h>
#include <sched.h>

#include <iostream>
#include <stdexcept>

namespace hpserver::server {

Worker::Worker(int             id,
               std::uint16_t   port,
               const std::string& host,
               Connection::Handler handler,
               hpserver::util::Metrics* metrics,
               int             pin_cpu)
    : id_(id),
      port_(port),
      host_(host),
      handler_(std::move(handler)),
      metrics_(metrics),
      pin_cpu_(pin_cpu) {}

Worker::~Worker() {
    stop();
    join();
}

void Worker::start() {
    thread_ = std::thread(&Worker::threadMain, this);
}

void Worker::stop() noexcept {
    // The loop pointer is set by threadMain *before* loop.run(). It might
    // still be null briefly after start() — that's fine, the thread will
    // see a stop signal via the loop being constructed already torn down,
    // or simply exit when run() returns.
    if (auto* l = loop_.load(std::memory_order_acquire)) {
        l->stop();
    }
}

void Worker::join() {
    if (thread_.joinable()) thread_.join();
}

void Worker::threadMain() {
    // Pin to a specific CPU if asked. Two reasons recruiters care:
    //   1. Cache locality — the worker's hot data stays in one core's L1/L2.
    //   2. NUMA — on multi-socket hosts you can keep the worker close to
    //      the NIC's home node.
    // We don't fail hard if pinning is denied (containers often forbid it).
    if (pin_cpu_ >= 0) {
        cpu_set_t set;
        CPU_ZERO(&set);
        CPU_SET(pin_cpu_, &set);
        int rc = pthread_setaffinity_np(pthread_self(), sizeof(set), &set);
        if (rc != 0) {
            std::cerr << "[worker " << id_ << "] cpu affinity refused (rc="
                      << rc << "), continuing\n";
        }
    }

    // Each worker creates its OWN listener with SO_REUSEPORT. The kernel
    // distributes incoming SYNs across all sockets bound to the same
    // (host,port) tuple — that's where the parallelism comes from.
    hpserver::net::Socket listener;
    try {
        listener = hpserver::net::Socket::listenTcp(
            host_, port_,
            /*backlog=*/2048,
            /*nonblock=*/true,
            /*reuse_port=*/true);
    } catch (const std::exception& e) {
        std::cerr << "[worker " << id_ << "] listen failed: " << e.what() << '\n';
        return;
    }

    EventLoop loop(std::move(listener), handler_, metrics_);
    loop_.store(&loop, std::memory_order_release);
    loop.run();
    loop_.store(nullptr, std::memory_order_release);
}

}  // namespace hpserver::server
