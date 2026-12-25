#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "reasoning_engine/reasoning_engine.hpp"

#include <string>
#include <vector>

namespace nexus {

/// A conceptual combination: two or more concepts merged into a new idea.
struct Combination {
    std::vector<ConceptId> sources;
    std::string label;
    std::vector<std::pair<RelationKind, ConceptId>> inherited;  ///< relations kept
    double novelty{0.0};
    double coherence{0.0};
    std::string rationale;
};

/// A discovered pattern: a recurring structure across concepts.
struct Pattern {
    std::string description;
    std::vector<ConceptId> members;
    RelationKind kind{RelationKind::Associated};
    double support{0.0};
    double strength{0.0};
};

/// Discovery engine: proposes things the system was not told. It recombines
/// concepts, spots recurring structures and turns them into hypotheses.
class DiscoveryEngine {
public:
    DiscoveryEngine(AtomStore& store, ReasoningEngine& reasoning,
                    Config config = default_config());

    /// Recombines two concepts into a composite idea, inheriting compatible
    /// relations from both parents.
    [[nodiscard]] Combination recombine(ConceptId a, ConceptId b) const;

    /// Finds structural patterns: groups of concepts sharing the same relation
    /// to the same target.
    [[nodiscard]] std::vector<Pattern> find_patterns(std::size_t minSupport = 3,
                                                     std::size_t limit = 8) const;

    /// Generates hypotheses from the strongest patterns and analogies.
    [[nodiscard]] std::vector<Hypothesis> generate_hypotheses(std::size_t limit = 8);

    /// Finds non-obvious associations: concept pairs connected by a short path
    /// but not directly related. These are the "interesting" connections.
    [[nodiscard]] std::vector<Combination> hidden_associations(std::size_t limit = 8) const;

    /// Scores how novel a concept is relative to existing knowledge.
    [[nodiscard]] double novelty_of(ConceptId id) const;

    /// Runs a full discovery cycle and stores the resulting hypotheses.
    [[nodiscard]] std::vector<Hypothesis> explore(std::size_t maxHypotheses = 8);

    /// Materializes a combination as a real concept in the store. The new
    /// concept inherits the compatible relations of its parents, carries
    /// Provenance::inference and a confidence equal to the combination's
    /// coherence. Returns the new concept id, or an invalid id when the
    /// combination is too incoherent or would contradict existing knowledge.
    ConceptId materialize(const Combination& combination);

private:
    AtomStore& store_;
    ReasoningEngine& reasoning_;
    Config config_;
};

}  // namespace nexus
