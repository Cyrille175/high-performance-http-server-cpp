#include "hpserver/util/metrics.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <vector>

namespace hpserver::util {

Metrics::Metrics() : start_(Clock::now()) {
    for (auto& s : samples_) s.store(0, std::memory_order_relaxed);
    last_snap_time_ns_.store(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            start_.time_since_epoch()).count(),
        std::memory_order_relaxed);
}

void Metrics::recordRequest(int status, std::chrono::nanoseconds latency) noexcept {
    requests_.fetch_add(1, std::memory_order_relaxed);

    if      (status >= 200 && status < 300) s2xx_.fetch_add(1, std::memory_order_relaxed);
    else if (status >= 300 && status < 400) s3xx_.fetch_add(1, std::memory_order_relaxed);
    else if (status >= 400 && status < 500) s4xx_.fetch_add(1, std::memory_order_relaxed);
    else if (status >= 500)                 s5xx_.fetch_add(1, std::memory_order_relaxed);

    auto us = std::chrono::duration_cast<std::chrono::microseconds>(latency).count();
    if (us < 0) us = 0;
    if (us > 0xFFFFFFFFLL) us = 0xFFFFFFFF;     // clamp to uint32 range

    auto idx = write_idx_.fetch_add(1, std::memory_order_relaxed) % kSampleRing;
    samples_[idx].store(static_cast<std::uint32_t>(us), std::memory_order_relaxed);
}

Metrics::Snapshot Metrics::snapshot() const noexcept {
    Snapshot s{};
    auto now = Clock::now();
    s.uptime_seconds = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(now - start_).count());

    s.total_requests   = requests_.load(std::memory_order_relaxed);
    s.total_connections= conns_.load(std::memory_order_relaxed);
    s.status_2xx       = s2xx_.load(std::memory_order_relaxed);
    s.status_3xx       = s3xx_.load(std::memory_order_relaxed);
    s.status_4xx       = s4xx_.load(std::memory_order_relaxed);
    s.status_5xx       = s5xx_.load(std::memory_order_relaxed);

    // copy out the ring; ignore zero slots (haven't been written yet)
    std::vector<std::uint32_t> v;
    v.reserve(kSampleRing);
    for (auto& slot : samples_) {
        auto x = slot.load(std::memory_order_relaxed);
        if (x != 0) v.push_back(x);
    }

    if (!v.empty()) {
        std::sort(v.begin(), v.end());
        s.lat_min_us = v.front();
        s.lat_max_us = v.back();
        s.lat_p50_us = v[v.size() / 2];
        s.lat_p99_us = v[(v.size() * 99) / 100];
    }

    // rolling 1s rate
    auto now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        now.time_since_epoch()).count();
    auto last_ns    = last_snap_time_ns_.exchange(now_ns, std::memory_order_relaxed);
    auto last_count = last_snap_count_.exchange(s.total_requests, std::memory_order_relaxed);
    auto dt_ns = now_ns - last_ns;
    if (dt_ns > 0) {
        auto delta = (s.total_requests > last_count) ? (s.total_requests - last_count) : 0;
        s.rps_1s = static_cast<double>(delta) * 1e9 / static_cast<double>(dt_ns);
    } else {
        s.rps_1s = 0.0;
    }

    return s;
}

// std::format would be nicer but it's still patchy on older toolchains;
// the JSON/Prometheus serializers below use plain snprintf — fast enough
// for /metrics-style endpoints (called ~once per second).

std::string Metrics::toJson(const Snapshot& s) {
    char buf[512];
    int n = std::snprintf(buf, sizeof(buf),
        "{"
        "\"uptime_seconds\":%llu,"
        "\"total_requests\":%llu,"
        "\"total_connections\":%llu,"
        "\"rps_1s\":%.3f,"
        "\"status\":{\"2xx\":%llu,\"3xx\":%llu,\"4xx\":%llu,\"5xx\":%llu},"
        "\"latency_us\":{\"min\":%llu,\"p50\":%llu,\"p99\":%llu,\"max\":%llu}"
        "}",
        static_cast<unsigned long long>(s.uptime_seconds),
        static_cast<unsigned long long>(s.total_requests),
        static_cast<unsigned long long>(s.total_connections),
        s.rps_1s,
        static_cast<unsigned long long>(s.status_2xx),
        static_cast<unsigned long long>(s.status_3xx),
        static_cast<unsigned long long>(s.status_4xx),
        static_cast<unsigned long long>(s.status_5xx),
        static_cast<unsigned long long>(s.lat_min_us),
        static_cast<unsigned long long>(s.lat_p50_us),
        static_cast<unsigned long long>(s.lat_p99_us),
        static_cast<unsigned long long>(s.lat_max_us));
    return std::string(buf, (n > 0) ? static_cast<std::size_t>(n) : 0);
}

std::string Metrics::toPrometheus(const Snapshot& s) {
    char buf[1024];
    int n = std::snprintf(buf, sizeof(buf),
        "# HELP hpserver_uptime_seconds Server uptime.\n"
        "# TYPE hpserver_uptime_seconds counter\n"
        "hpserver_uptime_seconds %llu\n"
        "# HELP hpserver_requests_total Total HTTP requests served.\n"
        "# TYPE hpserver_requests_total counter\n"
        "hpserver_requests_total %llu\n"
        "# HELP hpserver_connections_total Total TCP connections accepted.\n"
        "# TYPE hpserver_connections_total counter\n"
        "hpserver_connections_total %llu\n"
        "# HELP hpserver_responses_total HTTP responses by status class.\n"
        "# TYPE hpserver_responses_total counter\n"
        "hpserver_responses_total{class=\"2xx\"} %llu\n"
        "hpserver_responses_total{class=\"3xx\"} %llu\n"
        "hpserver_responses_total{class=\"4xx\"} %llu\n"
        "hpserver_responses_total{class=\"5xx\"} %llu\n"
        "# HELP hpserver_latency_us Request latency over recent window.\n"
        "# TYPE hpserver_latency_us gauge\n"
        "hpserver_latency_us{quantile=\"0\"} %llu\n"
        "hpserver_latency_us{quantile=\"0.5\"} %llu\n"
        "hpserver_latency_us{quantile=\"0.99\"} %llu\n"
        "hpserver_latency_us{quantile=\"1\"} %llu\n",
        static_cast<unsigned long long>(s.uptime_seconds),
        static_cast<unsigned long long>(s.total_requests),
        static_cast<unsigned long long>(s.total_connections),
        static_cast<unsigned long long>(s.status_2xx),
        static_cast<unsigned long long>(s.status_3xx),
        static_cast<unsigned long long>(s.status_4xx),
        static_cast<unsigned long long>(s.status_5xx),
        static_cast<unsigned long long>(s.lat_min_us),
        static_cast<unsigned long long>(s.lat_p50_us),
        static_cast<unsigned long long>(s.lat_p99_us),
        static_cast<unsigned long long>(s.lat_max_us));
    return std::string(buf, (n > 0) ? static_cast<std::size_t>(n) : 0);
}

}  // namespace hpserver::util
