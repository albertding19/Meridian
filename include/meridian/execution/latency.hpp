#pragma once

#include <chrono>
#include <cstdint>

namespace meridian::execution {

// Monotonic high-resolution timer for latency measurement.
// On x86_64 we use rdtsc via chrono's steady_clock, which on macOS/clang
// maps to mach_absolute_time (nanosecond precision, very low overhead).
class LatencyTimer {
public:
    using clock = std::chrono::steady_clock;
    using time_point = clock::time_point;

    static time_point now() noexcept { return clock::now(); }

    static std::uint64_t nanos_between(time_point start, time_point end) noexcept {
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count());
    }
};

// RAII scoped timer that accumulates into an external variable on destruction.
class ScopedLatency {
public:
    explicit ScopedLatency(std::uint64_t& out_nanos) noexcept
        : out_(out_nanos), start_(LatencyTimer::now()) {}
    ~ScopedLatency() noexcept {
        out_ += LatencyTimer::nanos_between(start_, LatencyTimer::now());
    }
    ScopedLatency(const ScopedLatency&)            = delete;
    ScopedLatency& operator=(const ScopedLatency&) = delete;

private:
    std::uint64_t& out_;
    LatencyTimer::time_point start_;
};

} // namespace meridian::execution
