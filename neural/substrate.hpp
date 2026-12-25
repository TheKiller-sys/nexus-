#pragma once

#include "cognitive_atoms/concept.hpp"
#include "cognitive_atoms/relation.hpp"
#include "core/types.hpp"
#include "infrastructure/ids.hpp"
#include "neural/hypervector.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace nexus::neural {

/// A concept found by the substrate, with the similarity that surfaced it.
struct SimilarConcept {
    ConceptId id;
    double similarity{0.0};
};

/// The sub-symbolic half of the architecture.
///
/// Each concept is represented by a distributed hypervector derived from its
/// name, kind and features — no gradient descent, no training loop, no
/// external model. Everything the substrate adds on top of the symbolic graph
/// comes from three operations on those vectors:
///
///   - generalization  : bundle a set of members into a prototype, then read
///                       back which concepts sit closest to it
///   - analogy         : a:b::c:? via bind/unbind (self-inverse product)
///   - contextualization: a decayed bundle of the concepts in focus, used to
///                       disambiguate and to predict what comes next
///
/// Learning is Hebbian: concepts that appear together strengthen their
/// association, and transitions are counted as observations arrive. None of
/// it is opaque — the whole state is inspectable and serializes to text.
class NeuralSubstrate {
public:
    explicit NeuralSubstrate(std::size_t dim = 1024);

    // --- encoding -----------------------------------------------------------

    /// Deterministic distributed representation of a concept. Two concepts
    /// with overlapping lexical/feature content land near each other.
    [[nodiscard]] HyperVector encode(const Concept& c) const;
    [[nodiscard]] HyperVector kind_vector(ConceptKind kind) const;
    [[nodiscard]] HyperVector role_vector(const std::string& role) const;

    // --- learning / observation --------------------------------------------

    /// Co-occurrence observation: every pair of concepts in `concepts` gets a
    /// Hebbian push, and the focus context rolls forward.
    void observe(const std::vector<ConceptId>& concepts, double weight = 1.0);
    /// Relation observation: strengthens the association and records the
    /// ordered transition so `predict_next` can use it.
    void observe_relation(const Relation& relation);
    /// Encodes a concept from the graph when it is not in the substrate yet.
    bool ensure(const Concept& c);

    // --- retrieval / inference ---------------------------------------------

    [[nodiscard]] bool has(ConceptId id) const;
    [[nodiscard]] HyperVector vector_of(ConceptId id) const;
    [[nodiscard]] std::size_t concept_count() const noexcept { return vectors_.size(); }
    [[nodiscard]] std::size_t association_count() const noexcept;
    [[nodiscard]] std::size_t transition_count() const noexcept;

    /// Nearest concepts to a seed by hypervector similarity.
    [[nodiscard]] std::vector<SimilarConcept> neighbours(ConceptId seed,
                                                         std::size_t k = 5) const;
    /// Nearest concepts to an arbitrary probe vector.
    [[nodiscard]] std::vector<SimilarConcept> nearest(const HyperVector& probe,
                                                      std::size_t k = 5) const;

    /// A prototype is the bundle of the member vectors: the centre of gravity
    /// of a set. Returns an empty vector when no member is known.
    [[nodiscard]] HyperVector prototype(const std::vector<ConceptId>& members) const;

    /// Solves a:b :: c:? by unbinding the relation from `c`.
    [[nodiscard]] std::optional<SimilarConcept> analogy(ConceptId a, ConceptId b,
                                                        ConceptId c) const;

    /// Predicts the concept most likely to follow `context` (ordered). Uses
    /// observed transitions plus contextual similarity.
    [[nodiscard]] std::optional<SimilarConcept> predict_next(
        const std::vector<ConceptId>& context) const;

    /// The current focus context as a single vector.
    [[nodiscard]] HyperVector context_vector() const;
    /// The concept that currently dominates the focus, if any.
    [[nodiscard]] std::optional<ConceptId> context_winner() const;
    /// Recent focus concepts, most recent last.
    [[nodiscard]] const std::vector<std::uint64_t>& context_ids() const noexcept {
        return context_;
    }

    /// Learned association strength in [0, 1] between two concepts.
    [[nodiscard]] double association(ConceptId a, ConceptId b) const;

    // --- persistence --------------------------------------------------------

    [[nodiscard]] std::string serialize() const;
    bool deserialize(const std::string& data);

    /// Translates every stored key through `remap` (old id -> new id). Needed
    /// after a reload: the atom store reassigns concept ids, and a vector keyed
    /// by a stale id would silently point at nothing.
    void remap_ids(const std::unordered_map<std::uint64_t, std::uint64_t>& remap);

    [[nodiscard]] std::size_t dim() const noexcept { return dim_; }

private:
    HyperVector encode_name(const std::string& canonical) const;
    void push_context(std::uint64_t id);
    void reinforce(std::uint64_t a, std::uint64_t b, double delta);

    std::size_t dim_;
    std::unordered_map<std::uint64_t, HyperVector> vectors_;
    /// a -> (b -> weight)
    std::unordered_map<std::uint64_t, std::unordered_map<std::uint64_t, double>> weights_;
    /// a -> (b -> observed transitions)
    std::unordered_map<std::uint64_t, std::unordered_map<std::uint64_t, double>> transitions_;
    /// Ring of recent focus ids (most recent last).
    std::vector<std::uint64_t> context_;
    static constexpr std::size_t kContextWindow = 8;
};

}  // namespace nexus::neural
