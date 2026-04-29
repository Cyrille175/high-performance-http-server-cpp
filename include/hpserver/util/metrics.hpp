#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>

namespace hpserver::util {

// Lightweight server-wide metrics. All counters are atomic so the (eventual)
// multi-threaded reactor can update them without locking.
//
// Latency tracking is a ring of fixed-size samples — when computing p99
// we snapshot the ring and sort a copy. Cheap and good enough for a 1k
// sample window, which covers the last few seconds of traffic in any
// real workload.
class Metrics {
public:
    static constexpr std::size_t kSampleRing = 1024;

    Metrics();

    // Bumped once per accepted client connection.
    void recordConnection() noexcept { conns_.fetch_add(1, std::memory_order_relaxed); }

    // Called from the request handler with the response status and the
    // wall-clock latency of the request (start to send).
    void recordRequest(int status, std::chrono::nanoseconds latency) noexcept;

    // Snapshot of current counters + computed percentiles.
    struct Snapshot {
        std::uint64_t uptime_seconds;
        std::uint64_t total_requests;
        std::uint64_t total_connections;
        std::uint64_t status_2xx;
        std::uint64_t status_3xx;
        std::uint64_t status_4xx;
        std::uint64_t status_5xx;
        // latency in microseconds — easier to read than nanoseconds and
        // more meaningful than millis at hpserver's target speeds.
        std::uint64_t lat_min_us;
        std::uint64_t lat_p50_us;
        std::uint64_t lat_p99_us;
        std::uint64_t lat_max_us;
        // 1-second instantaneous rate, derived by the snapshot caller.
        double         rps_1s;
    };

    // Computes percentiles from the ring; takes a copy under no lock,
    // sorts it, then reports. Cost is O(N log N) with N = kSampleRing.
    [[nodiscard]] Snapshot snapshot() const noexcept;

    // JSON serializer for /api/stats and Prometheus exposition for /metrics.
    [[nodiscard]] static std::string toJson(const Snapshot& s);
    [[nodiscard]] static std::string toPrometheus(const Snapshot& s);

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point                                  start_;

    std::atomic<std::uint64_t>                         requests_{0};
    std::atomic<std::uint64_t>                         conns_{0};
    std::atomic<std::uint64_t>                         s2xx_{0};
    std::atomic<std::uint64_t>                         s3xx_{0};
    std::atomic<std::uint64_t>                         s4xx_{0};
    std::atomic<std::uint64_t>                         s5xx_{0};

    // Ring buffer of latency samples (microseconds) + write index.
    // We don't care about exact ordering — readers see whatever's there.
    mutable std::array<std::atomic<std::uint32_t>, kSampleRing> samples_{};
    std::atomic<std::uint32_t>                         write_idx_{0};

    // For computing rolling RPS: we keep a tiny ring of (timestamp, count)
    // sampled by the reader.
    mutable std::atomic<std::uint64_t>                 last_snap_count_{0};
    mutable std::atomic<std::int64_t>                  last_snap_time_ns_{0};
};

}  // namespace hpserver::util
