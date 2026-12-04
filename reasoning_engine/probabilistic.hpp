#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "reasoning_engine/deductive.hpp"

#include <vector>

namespace nexus {

/// Probabilistic reasoning over the knowledge graph. Uses Bayes' rule with
/// priors derived from concept confidence and likelihoods derived from relation
/// weights. Deliberately simple: no factor graphs, no MCMC.
class ProbabilisticReasoner {
public:
    explicit ProbabilisticReasoner(AtomStore& store, Config config = default_config());

    /// P(hypothesis | evidence) using Bayes with a prior from confidence and a
    /// likelihood from the strength of the connecting relation.
    [[nodiscard]] double posterior(ConceptId hypothesis, ConceptId evidence) const;

    /// Propagates belief along a chain of relations, multiplying conditional
    /// probabilities with a damping factor.
    [[nodiscard]] Inference propagate(ConceptId start, std::size_t maxDepth = 4) const;

    /// Combines multiple independent evidence sources for one hypothesis using
    /// a naive Bayes assumption.
    [[nodiscard]] double combine_evidence(ConceptId hypothesis,
                                          const std::vector<ConceptId>& evidence) const;

    /// Returns the most probable conclusion among candidates.
    [[nodiscard]] std::vector<Inference> rank(const std::vector<ConceptId>& candidates,
                                              ConceptId evidence, std::size_t limit = 5) const;

private:
    [[nodiscard]] double prior(ConceptId id) const;
    [[nodiscard]] double likelihood(ConceptId hypothesis, ConceptId evidence) const;

    AtomStore& store_;
    Config config_;
};

}  // namespace nexus
