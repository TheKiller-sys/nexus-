#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "reasoning_engine/abductive.hpp"
#include "reasoning_engine/analogical.hpp"
#include "reasoning_engine/causal.hpp"
#include "reasoning_engine/deductive.hpp"
#include "reasoning_engine/inductive.hpp"
#include "reasoning_engine/probabilistic.hpp"

#include <string>
#include <vector>

namespace nexus {

/// Result of a full reasoning pass: every inference produced, ordered by
/// confidence, plus the chains that justified them.
struct ReasoningResult {
    std::vector<Inference> inferences;
    std::vector<ReasoningChain> chains;
    double aggregateConfidence{0.0};
    bool consistent{true};
    std::vector<Contradiction> contradictions;
    /// True when at least one inference rested on an edge the store knows to be
    /// disputed. Callers must present the answer as hypothetical, not solid.
    bool disputed{false};
    std::string summary;
};

/// Facade over the six reasoning modes. Chooses which modes to run based on the
/// query shape, then merges and deduplicates the conclusions.
class ReasoningEngine {
public:
    ReasoningEngine(AtomStore& store, Config config = default_config());

    /// Runs every applicable mode for a set of premise concepts.
    [[nodiscard]] ReasoningResult reason(const std::vector<ConceptId>& premises);

    /// Runs only the mode requested. Used by the self-organizing layer.
    [[nodiscard]] ReasoningResult reason_with(Inference::Mode mode,
                                              const std::vector<ConceptId>& premises);

    /// Answers "why is X the case?" by chaining abduction + deduction.
    [[nodiscard]] ReasoningResult explain(ConceptId observation);

    /// Checks logical consistency of a set of conclusions.
    [[nodiscard]] std::vector<Contradiction> check_logic(const std::vector<Inference>& infs) const;

    /// Prunes conclusions whose confidence is below the configured floor.
    [[nodiscard]] std::vector<Inference> prune(const std::vector<Inference>& infs) const;

    [[nodiscard]] DeductiveReasoner& deductive() noexcept { return deductive_; }
    [[nodiscard]] InductiveReasoner& inductive() noexcept { return inductive_; }
    [[nodiscard]] AbductiveReasoner& abductive() noexcept { return abductive_; }
    [[nodiscard]] AnalogicalReasoner& analogical() noexcept { return analogical_; }
    [[nodiscard]] CausalReasoner& causal() noexcept { return causal_; }
    [[nodiscard]] ProbabilisticReasoner& probabilistic() noexcept { return probabilistic_; }

private:
    [[nodiscard]] static std::vector<Inference> dedupe(std::vector<Inference> infs);

    AtomStore& store_;
    Config config_;
    DeductiveReasoner deductive_;
    InductiveReasoner inductive_;
    AbductiveReasoner abductive_;
    AnalogicalReasoner analogical_;
    CausalReasoner causal_;
    ProbabilisticReasoner probabilistic_;
};

}  // namespace nexus
