#include <atomic>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>

#include "assets.hpp"

#include "hpserver/http/parser.hpp"
#include "hpserver/http/response.hpp"
#include "hpserver/server/thread_pool.hpp"
#include "hpserver/util/metrics.hpp"

namespace {

std::atomic<bool>                  g_running{true};
hpserver::server::ThreadPool*      g_pool = nullptr;
hpserver::util::Metrics            g_metrics;

void onSignal(int) {
    g_running.store(false, std::memory_order_relaxed);
    if (g_pool) g_pool->stop();
}

using namespace hpserver::http;

Response notFound() { Response r(404); r.setBody("not found\n"); return r; }
Response stats()    {
    Response r(200);
    r.setBodyOwned(hpserver::util::Metrics::toJson(g_metrics.snapshot()),
                   "application/json")
     .addHeader("Cache-Control", "no-store");
    return r;
}
Response prom()     {
    Response r(200);
    r.setBodyOwned(hpserver::util::Metrics::toPrometheus(g_metrics.snapshot()),
                   "text/plain; version=0.0.4");
    return r;
}
Response home()     {
    Response r(200);
    r.setBody(hpserver::assets::homepage, "text/html; charset=utf-8");
    return r;
}

Response dispatch(const Request& req) {
    if (req.method == Method::Get) {
        if (req.path == "/")          return home();
        if (req.path == "/api/stats") return stats();
        if (req.path == "/metrics")   return prom();
        if (req.path == "/hello") {
            Response r(200);
            r.setBody("hello!\n");
            return r;
        }
        if (req.path == "/goodbye") {
            Response r(200);
            r.setBody("bye!\n");
            return r;
        }
    }
    return notFound();
}

struct Args {
    std::string   host        = "0.0.0.0";
    std::uint16_t port        = 8080;
    int           threads     = 0;     // 0 means auto = hardware_concurrency
    bool          pin_cpus    = false;
    bool          help        = false;
};

void usage(const char* prog) {
    std::cout
        << "usage: " << prog << " [options]\n"
        << "  --host HOST       bind address (default 0.0.0.0)\n"
        << "  --port N          listen port (default 8080)\n"
        << "  --threads N       number of workers (default = CPU count)\n"
        << "  --pin             pin each worker to a CPU core\n"
        << "  -h, --help        show this help\n";
}

Args parseArgs(int argc, char** argv) {
    Args a;
    for (int i = 1; i < argc; ++i) {
        std::string_view s = argv[i];
        auto next = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                std::cerr << "missing value for " << name << '\n';
                std::exit(2);
            }
            return argv[++i];
        };
        if (s == "--host")           a.host = next("--host");
        else if (s == "--port")      a.port = static_cast<std::uint16_t>(std::atoi(next("--port")));
        else if (s == "--threads")   a.threads = std::atoi(next("--threads"));
        else if (s == "--pin")       a.pin_cpus = true;
        else if (s == "-h" || s == "--help") a.help = true;
        else {
            std::cerr << "unknown option: " << s << '\n';
            std::exit(2);
        }
    }
    return a;
}

}  // namespace

int main(int argc, char** argv) {
    Args args = parseArgs(argc, argv);
    if (args.help) { usage(argv[0]); return 0; }
    if (args.threads <= 0) {
        int hw = static_cast<int>(std::thread::hardware_concurrency());
        args.threads = hw > 0 ? hw : 1;
    }

    std::signal(SIGINT,  onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGPIPE, SIG_IGN);

    try {
        std::cout << "hpserver — epoll edge-triggered, " << args.threads
                  << " worker(s)" << (args.pin_cpus ? " (pinned)" : "")
                  << "\nlistening on " << args.host << ":" << args.port << "\n"
                  << "  GET /           live dashboard (HTML)\n"
                  << "  GET /api/stats  metrics as JSON\n"
                  << "  GET /metrics    metrics as Prometheus exposition\n"
                  << "  GET /hello      plain text demo\n"
                  << "  GET /goodbye    plain text demo\n";

        hpserver::server::ThreadPool::Config cfg;
        cfg.host        = args.host;
        cfg.port        = args.port;
        cfg.num_workers = args.threads;
        cfg.pin_cpus    = args.pin_cpus;
        cfg.handler     = &dispatch;
        cfg.metrics     = &g_metrics;

        hpserver::server::ThreadPool pool(std::move(cfg));
        g_pool = &pool;
        pool.start();
        pool.join();

        std::cout << "shutdown.\n";
    } catch (const std::exception& e) {
        std::cerr << "fatal: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
