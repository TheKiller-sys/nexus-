#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "reasoning_engine/deductive.hpp"

#include <string>
#include <vector>

namespace nexus {

/// One link of a reasoning chain that failed structural validation.
struct WeakLink {
    std::size_t index{0};        ///< position in the chain
    std::string reason;          ///< why it does not follow
    double severity{0.5};        ///< [0,1], how much it degrades the chain
};

/// The result of auditing a chain: not whether the conclusions are *true*, but
/// whether they actually *follow* from what precedes them. This is the
/// capability a fixed-weight model cannot offer, because its reasoning is
/// implicit. NEXUS can inspect its own chain because the chain is data.
struct ChainAudit {
    bool valid{true};
    std::vector<WeakLink> weak_links;
    std::vector<ConceptId> unsupported_premises;
    std::vector<ConceptId> circular;
    double penalty{1.0};         ///< multiplier to apply to the chain confidence
    std::string summary;

    [[nodiscard]] bool has_issues() const noexcept {
        return !valid || !weak_links.empty() || !unsupported_premises.empty() ||
               !circular.empty();
    }
};

/// Audits reasoning chains for structural validity.
class ChainAuditor {
public:
    explicit ChainAuditor(AtomStore& store);

    /// Audits a full ReasoningChain step by step.
    [[nodiscard]] ChainAudit audit(const ReasoningChain& chain) const;

    /// Audits a bare sequence of inferences.
    [[nodiscard]] ChainAudit audit(const std::vector<Inference>& steps) const;

    /// Returns the confidence the chain should carry after audit: the raw
    /// aggregate multiplied by the penalty for weak links.
    [[nodiscard]] double audited_confidence(const ReasoningChain& chain) const;

private:
    /// True when the store has a relation that directly justifies `step`.
    [[nodiscard]] bool step_is_grounded(const Inference& step) const;

    /// True when `step`'s conclusion is reachable from its premises by any
    /// stored relation, i.e. the step is not a non-sequitur.
    [[nodiscard]] bool step_follows(const Inference& step) const;

    AtomStore& store_;
};

}  // namespace nexus
