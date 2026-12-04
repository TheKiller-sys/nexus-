#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "reasoning_engine/deductive.hpp"

#include <vector>

namespace nexus {

/// Abductive reasoning: given an observation, find the best explanation among
/// known causes. This is inference to the best explanation, scored by prior
/// plausibility and explanatory coverage.
class AbductiveReasoner {
public:
    explicit AbductiveReasoner(AtomStore& store, Config config = default_config());

    /// Returns candidate causes for an observed concept, ranked by score.
    [[nodiscard]] std::vector<Inference> explain(ConceptId observation,
                                                 std::size_t limit = 5) const;

    /// Given a set of observations, finds the single hypothesis that explains
    /// the most of them.
    [[nodiscard]] std::vector<Inference> best_explanation(
        const std::vector<ConceptId>& observations, std::size_t limit = 3) const;

private:
    AtomStore& store_;
    Config config_;
};

}  // namespace nexus
