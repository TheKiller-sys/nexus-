#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "intuitive_core/intuitive_core.hpp"
#include "reasoning_engine/reasoning_engine.hpp"

#include <string>
#include <vector>

namespace nexus {

/// The verdict the analytical core reaches about an intuition.
struct Verdict {
    enum class Status {
        Accepted,     ///< verified, can be used
        Weakened,     ///< partially supported, use with caution
        Rejected,     ///< contradicted or unsupported
        Undecidable,  ///< not enough knowledge to judge
    };

    Status status{Status::Undecidable};
    double support{0.0};
    double opposition{0.0};
    std::string justification;
    std::vector<ConceptId> requiredKnowledge;

    [[nodiscard]] const char* status_name() const noexcept;
    [[nodiscard]] bool usable() const noexcept {
        return status == Status::Accepted || status == Status::Weakened;
    }
};

/// The analytical core. Slow, thorough, skeptical. It takes each intuition and
/// attempts to verify or refute it using deduction, causal analysis and
/// contradiction detection. This is the System-2 half.
class AnalyticalCore {
public:
    AnalyticalCore(AtomStore& store, ReasoningEngine& reasoning, Config config = default_config());

    /// Verifies a single intuition.
    [[nodiscard]] Verdict verify(const Intuition& intuition);

    /// Verifies a batch, returning verdicts in the same order.
    [[nodiscard]] std::vector<Verdict> verify_all(const std::vector<Intuition>& intuitions);

    /// Decomposes a problem into subproblems that can be attacked separately.
    [[nodiscard]] std::vector<std::string> decompose(const std::vector<ConceptId>& problem) const;

    /// Checks whether a conclusion contradicts established knowledge.
    [[nodiscard]] std::vector<Contradiction> find_conflicts(const Intuition& intuition) const;

    /// Evaluates the quality of the evidence behind a claim.
    [[nodiscard]] double evaluate_evidence(const std::vector<ConceptId>& claims) const;

    /// Corrects a conclusion that failed verification, proposing a repair.
    [[nodiscard]] std::string correct(const Intuition& intuition, const Verdict& verdict) const;

    /// Traces a symptom back to its root cause: the furthest upstream concept
    /// that has no incoming cause of its own. Returns the chain and the
    /// discarded branches with the reason they were dropped.
    struct RootCause {
        ConceptId symptom;
        ConceptId root;
        std::vector<ConceptId> chain;          ///< symptom -> ... -> root
        std::vector<ConceptId> discarded;      ///< branches not followed
        double confidence{0.0};
        std::string summary;
    };
    [[nodiscard]] RootCause root_cause(ConceptId symptom, std::size_t maxDepth = 4) const;

private:
    AtomStore& store_;
    ReasoningEngine& reasoning_;
    Config config_;
};

}  // namespace nexus
