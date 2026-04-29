#include "hpserver/server/thread_pool.hpp"

#include <thread>

namespace hpserver::server {

ThreadPool::ThreadPool(Config cfg) : cfg_(std::move(cfg)) {
    if (cfg_.num_workers < 1) cfg_.num_workers = 1;
}

void ThreadPool::start() {
    int hw = static_cast<int>(std::thread::hardware_concurrency());
    if (hw < 1) hw = 1;

    workers_.reserve(static_cast<std::size_t>(cfg_.num_workers));
    for (int i = 0; i < cfg_.num_workers; ++i) {
        int pin = cfg_.pin_cpus ? (i % hw) : -1;
        workers_.emplace_back(std::make_unique<Worker>(
            i, cfg_.port, cfg_.host, cfg_.handler, cfg_.metrics, pin));
        workers_.back()->start();
    }
}

void ThreadPool::stop() noexcept {
    for (auto& w : workers_) w->stop();
}

void ThreadPool::join() {
    for (auto& w : workers_) w->join();
}

}  // namespace hpserver::server
