#include "infrastructure/ids.hpp"

namespace nexus {

IdGenerator& IdGenerator::instance() {
    static IdGenerator generator;
    return generator;
}

std::uint64_t IdGenerator::next() {
    return counter_.fetch_add(1, std::memory_order_relaxed);
}

std::uint64_t IdGenerator::peek() const noexcept {
    return counter_.load(std::memory_order_relaxed);
}

}  // namespace nexus
