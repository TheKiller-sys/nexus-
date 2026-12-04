#include "infrastructure/clock.hpp"

namespace nexus {

std::int64_t now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::int64_t now_steady_ns() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

std::int64_t now_us() {
    using namespace std::chrono;
    return duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
}

ScopedTimer::ScopedTimer() : start_(std::chrono::steady_clock::now()) {}

ScopedTimer::~ScopedTimer() = default;

std::int64_t ScopedTimer::elapsed_ns() const {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now() - start_).count();
}

}  // namespace nexus
