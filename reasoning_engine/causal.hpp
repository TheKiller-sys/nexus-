#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "reasoning_engine/deductive.hpp"

#include <vector>

namespace nexus {

/// A causal path: a chain of cause relations with an aggregate strength.
struct CausalPath {
    std::vector<ConceptId> nodes;
    std::vector<RelationId> edges;
    double strength{0.0};
    std::string summary;
};

/// Causal reasoning: forward and backward traversal of cause/effect chains,
/// plus intervention analysis ("if I remove X, what breaks?").
class CausalReasoner {
public:
    explicit CausalReasoner(AtomStore& store, Config config = default_config());

    /// Forward: what does `cause` lead to?
    [[nodiscard]] std::vector<CausalPath> effects_of(ConceptId cause, std::size_t maxDepth = 4,
                                                     std::size_t limit = 8) const;

    /// Backward: what could have caused `effect`?
    [[nodiscard]] std::vector<CausalPath> causes_of(ConceptId effect, std::size_t maxDepth = 4,
                                                    std::size_t limit = 8) const;

    /// Intervention: remove `intervened` from the graph and report which
    /// downstream concepts lose their causal support.
    [[nodiscard]] std::vector<ConceptId> downstream_of(ConceptId intervened,
                                                       std::size_t maxDepth = 4) const;

    /// Detects causal cycles, which are almost always an error.
    [[nodiscard]] std::vector<std::vector<ConceptId>> detect_cycles() const;

    /// Infers a cause relation from strong temporal + spatial co-occurrence.
    [[nodiscard]] std::vector<Inference> infer_causes(std::size_t minSupport = 2) const;

private:
    [[nodiscard]] std::vector<CausalPath> traverse(ConceptId start, bool forward,
                                                   std::size_t maxDepth,
                                                   std::size_t limit) const;

    AtomStore& store_;
    Config config_;
};

}  // namespace nexus
