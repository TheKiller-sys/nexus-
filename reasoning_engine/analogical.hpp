#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "reasoning_engine/deductive.hpp"

#include <vector>

namespace nexus {

/// A structural mapping between two concepts discovered by analogy.
struct Analogy {
    ConceptId source;
    ConceptId target;
    double similarity{0.0};
    std::vector<std::pair<RelationKind, ConceptId>> transferable;  ///< relations to transfer
    std::string explanation;
};

/// Analogical reasoning: find concepts with similar relational structure and
/// transfer knowledge from one to the other. This is how NEXUS reasons about
/// things it has never seen by mapping them onto things it knows.
class AnalogicalReasoner {
public:
    explicit AnalogicalReasoner(AtomStore& store, Config config = default_config());

    /// Finds the best structural analogues of a concept.
    [[nodiscard]] std::vector<Analogy> find_analogies(ConceptId source,
                                                      std::size_t limit = 5,
                                                      double minSimilarity = 0.4) const;

    /// Transfers relations from source to target. Returns the inferences that
    /// would be added (does not mutate the store).
    [[nodiscard]] std::vector<Inference> transfer(ConceptId source, ConceptId target) const;

    /// Applies a transfer to the store. Each transferred relation is marked as
    /// an inference with confidence = similarity * 0.8, and skipped if it would
    /// duplicate an existing edge or create a contradiction. Returns the
    /// relations actually created.
    std::vector<RelationId> apply_transfer(ConceptId source, ConceptId target,
                                           double minSimilarity = 0.4);

    /// Solves "A is to B as C is to ?" by finding the relation between A and B
    /// and applying it to C.
    [[nodiscard]] std::vector<Inference> solve_analogy(ConceptId a, ConceptId b, ConceptId c,
                                                       std::size_t limit = 5) const;

private:
    [[nodiscard]] double structural_signature(ConceptId id) const;

    AtomStore& store_;
    Config config_;
};

}  // namespace nexus
