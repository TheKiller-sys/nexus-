#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "core/types.hpp"
#include "infrastructure/config.hpp"

#include <string>
#include <vector>

namespace nexus {

/// One option under evaluation.
struct Alternative {
    std::string label;
    std::vector<ConceptId> supporting;
    std::vector<ConceptId> opposing;
    double expectedValue{0.0};
    double risk{0.0};
    double confidence{0.0};
    double cost{0.0};
};

/// The decision the engine reached, with the reasoning that produced it.
struct Decision {
    Alternative chosen;
    std::vector<Alternative> considered;
    double confidence{0.0};
    std::string rationale;
    std::vector<std::string> caveats;
    bool needs_review{false};
};

/// Decision engine: scores alternatives on multiple criteria and selects one.
/// Criteria are explicit so the decision can be audited and revised.
class DecisionEngine {
public:
    explicit DecisionEngine(AtomStore& store, Config config = default_config());

    /// Builds an alternative from a hypothesis, using its evidence as support.
    [[nodiscard]] Alternative from_hypothesis(HypothesisId id) const;

    /// Scores an alternative on all criteria.
    void score(Alternative& alt) const;

    /// Selects the best alternative among candidates.
    [[nodiscard]] Decision decide(const std::vector<Alternative>& alternatives);

    /// Selects the best hypothesis among a set.
    [[nodiscard]] Decision decide_hypothesis(const std::vector<HypothesisId>& candidates);

    /// Re-evaluates a decision with new information and reports whether the
    /// choice changes.
    [[nodiscard]] Decision review(const Decision& previous,
                                  const std::vector<Alternative>& updated);

    [[nodiscard]] double risk_aversion() const noexcept { return riskAversion_; }

private:
    [[nodiscard]] double utility(const Alternative& alt) const;

    AtomStore& store_;
    Config config_;
    double riskAversion_{0.5};
};

}  // namespace nexus
