#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "reasoning_engine/deductive.hpp"

#include <string>
#include <vector>

namespace nexus {

/// Inductive reasoning: generalize from observed instances. Given N concepts
/// sharing a property, infer that the property holds for their common
/// superclass or for the group as a whole.
class InductiveReasoner {
public:
    explicit InductiveReasoner(AtomStore& store, Config config = default_config());

    /// Looks for properties shared by several instances of the same class and
    /// proposes a generalization. Returns one inference per candidate property.
    [[nodiscard]] std::vector<Inference> generalize(ConceptId cls,
                                                    std::size_t minSupport = 2) const;

    /// Given a set of observations, estimates the probability that a property
    /// holds for a new instance (simple frequency estimate with smoothing).
    [[nodiscard]] double estimate_property_probability(ConceptId cls, ConceptId property,
                                                       std::size_t& support,
                                                       std::size_t& total) const;

    /// Full induction pass over the store, returning the strongest
    /// generalizations found.
    [[nodiscard]] std::vector<Inference> induce(std::size_t maxResults = 16) const;

private:
    AtomStore& store_;
    Config config_;
};

}  // namespace nexus
