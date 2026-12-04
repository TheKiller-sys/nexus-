#pragma once

#include "cognitive_atoms/atom_store.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// Result of a semantic retrieval: a concept plus the path that reached it.
struct SemanticHit {
    ConceptId conceptId;
    double score{0.0};
    std::size_t depth{0};
    std::string via;  ///< description of the traversal path
};

/// Semantic memory: the long-term, structured knowledge store. It wraps the
/// AtomStore and adds retrieval strategies (by name, by feature similarity, by
/// graph spread) plus consolidation of duplicate concepts.
class SemanticMemory {
public:
    explicit SemanticMemory(AtomStore& store);

    /// Direct lookup by surface form.
    [[nodiscard]] std::optional<ConceptId> lookup(const std::string& surface) const;

    /// Spreading activation from a set of seeds. Score decays with distance and
    /// is weighted by relation confidence.
    [[nodiscard]] std::vector<SemanticHit> spread_activation(const std::vector<ConceptId>& seeds,
                                                             std::size_t maxDepth = 2,
                                                             std::size_t limit = 16) const;

    /// Feature-based similarity search over all concepts of a given kind.
    [[nodiscard]] std::vector<SemanticHit> similar_to(ConceptId seed, std::size_t limit = 8,
                                                      double minScore = 0.3) const;

    /// Merges near-duplicate concepts, rewiring relations to the survivor.
    /// Returns the number of merges performed.
    std::size_t consolidate(double threshold = 0.92);

    /// Concepts that have not been touched for a long time and have low
    /// confidence. Candidates for pruning.
    [[nodiscard]] std::vector<ConceptId> stale(std::int64_t olderThanMs,
                                               double maxConfidence = 0.3) const;

    [[nodiscard]] std::size_t size() const noexcept { return store_.concept_count(); }

private:
    AtomStore& store_;
};

}  // namespace nexus
