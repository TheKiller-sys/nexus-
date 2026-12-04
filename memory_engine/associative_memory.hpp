#pragma once

#include "cognitive_atoms/atom_store.hpp"

#include <unordered_map>
#include <vector>

namespace nexus {

/// Associative memory: a co-occurrence matrix over concepts. Whenever two
/// concepts appear in the same frame, their association strength increases.
/// Retrieval returns the strongest associates of a concept, which is the
/// substrate the intuitive core uses for fast "gut feeling" connections.
class AssociativeMemory {
public:
    /// Reinforces association between two concepts. Symmetric.
    void associate(ConceptId a, ConceptId b, double strength = 1.0);

    /// Reinforces all pairwise associations inside a co-occurrence set.
    void associate_set(const std::vector<ConceptId>& concepts, double strength = 0.5);

    /// Returns the strongest associates of a concept, with their weights.
    [[nodiscard]] std::vector<std::pair<ConceptId, double>> associates(
        ConceptId id, std::size_t limit = 8) const;

    /// Association strength between two concepts, normalized to [0,1].
    [[nodiscard]] double strength(ConceptId a, ConceptId b) const;

    /// Applies global decay so old associations fade unless reinforced.
    void decay(double factor = 0.98);

    [[nodiscard]] std::size_t pair_count() const noexcept { return pairs_.size(); }
    void clear();

private:
    // Key is a canonical ordered pair packed into a single 64-bit value.
    static std::uint64_t key(ConceptId a, ConceptId b);
    std::unordered_map<std::uint64_t, double> pairs_;
    std::unordered_map<std::uint64_t, std::vector<std::uint64_t>> adjacency_;
    double maxWeight_{1.0};
};

}  // namespace nexus
