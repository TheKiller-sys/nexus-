#pragma once

#include <chrono>
#include <cstdint>

namespace nexus {

/// Milliseconds since the unix epoch. Monotonic enough for tracing purposes.
std::int64_t now_ms();

/// High resolution monotonic counter for latency measurement.
std::int64_t now_steady_ns();

/// Wall-clock microseconds since epoch.
std::int64_t now_us();

/// Simple scoped timer that reports elapsed nanoseconds on scope exit.
class ScopedTimer {
public:
    ScopedTimer();
    ~ScopedTimer();
    [[nodiscard]] std::int64_t elapsed_ns() const;

private:
    std::chrono::steady_clock::time_point start_;
};

}  // namespace nexus
