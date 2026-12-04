#include "memory_engine/associative_memory.hpp"

#include <algorithm>

namespace nexus {

std::uint64_t AssociativeMemory::key(ConceptId a, ConceptId b) {
    std::uint64_t lo = std::min(a.value(), b.value());
    std::uint64_t hi = std::max(a.value(), b.value());
    // Cantor-like packing that stays collision free for ids < 2^32.
    return (hi << 32) | (lo & 0xFFFFFFFFull);
}

void AssociativeMemory::associate(ConceptId a, ConceptId b, double strength) {
    if (!a.valid() || !b.valid() || a == b) return;
    const std::uint64_t k = key(a, b);
    double& w = pairs_[k];
    w += strength;
    maxWeight_ = std::max(maxWeight_, w);

    auto& adj = adjacency_[a.value()];
    if (std::find(adj.begin(), adj.end(), k) == adj.end()) adj.push_back(k);
    auto& adj2 = adjacency_[b.value()];
    if (std::find(adj2.begin(), adj2.end(), k) == adj2.end()) adj2.push_back(k);
}

void AssociativeMemory::associate_set(const std::vector<ConceptId>& concepts, double strength) {
    for (std::size_t i = 0; i < concepts.size(); ++i) {
        for (std::size_t j = i + 1; j < concepts.size(); ++j) {
            associate(concepts[i], concepts[j], strength);
        }
    }
}

std::vector<std::pair<ConceptId, double>> AssociativeMemory::associates(ConceptId id,
                                                                        std::size_t limit) const {
    std::vector<std::pair<ConceptId, double>> out;
    auto it = adjacency_.find(id.value());
    if (it == adjacency_.end()) return out;

    for (auto k : it->second) {
        auto pit = pairs_.find(k);
        if (pit == pairs_.end()) continue;
        const std::uint64_t lo = k & 0xFFFFFFFFull;
        const std::uint64_t hi = k >> 32;
        const std::uint64_t other = (lo == id.value()) ? hi : lo;
        const double normalized = maxWeight_ > 0.0 ? pit->second / maxWeight_ : 0.0;
        out.emplace_back(ConceptId(other), normalized);
    }

    std::sort(out.begin(), out.end(),
              [](const auto& a, const auto& b) { return a.second > b.second; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

double AssociativeMemory::strength(ConceptId a, ConceptId b) const {
    auto it = pairs_.find(key(a, b));
    if (it == pairs_.end()) return 0.0;
    return maxWeight_ > 0.0 ? it->second / maxWeight_ : 0.0;
}

void AssociativeMemory::decay(double factor) {
    maxWeight_ = 0.0;
    for (auto it = pairs_.begin(); it != pairs_.end();) {
        it->second *= factor;
        if (it->second < 0.05) {
            it = pairs_.erase(it);
            continue;
        }
        maxWeight_ = std::max(maxWeight_, it->second);
        ++it;
    }
}

void AssociativeMemory::clear() {
    pairs_.clear();
    adjacency_.clear();
    maxWeight_ = 1.0;
}

}  // namespace nexus
