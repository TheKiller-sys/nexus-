#pragma once

#include "cognitive_atoms/concept.hpp"
#include "cognitive_atoms/evidence.hpp"
#include "cognitive_atoms/hypothesis.hpp"
#include "cognitive_atoms/relation.hpp"
#include "core/types.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nexus {

/// Result of a contradiction scan between two concepts or relations.
struct Contradiction {
    enum class Type {
        ConflictingProperty,   ///< A has property P and not-P
        CyclicIsA,             ///< A is-a B and B is-a A
        ConflictingRelation,   ///< same edge asserted with opposite polarity
        DuplicateConcept,      ///< two concepts with near identical identity
        EvidenceConflict,      ///< evidence supports and refutes equally
    };

    Type type{Type::ConflictingProperty};
    std::string description;
    ConceptId subject;
    ConceptId object;
    RelationId relationA;
    RelationId relationB;
    double severity{0.5};

    [[nodiscard]] const char* type_name() const noexcept;
};

/// Central knowledge store. Owns every concept, relation, hypothesis and piece
/// of evidence. All engines read from and write to this store through a narrow
/// API so no subsystem can corrupt cognitive state silently.
class AtomStore {
public:
    explicit AtomStore(std::size_t maxConcepts = 200000);

    // --- Concepts -----------------------------------------------------------
    Concept& add(Concept conceptRef);
    [[nodiscard]] Concept* find(ConceptId id);
    [[nodiscard]] const Concept* find(ConceptId id) const;
    [[nodiscard]] Concept* find_by_canonical(const std::string& canonical);
    [[nodiscard]] const Concept* find_by_canonical(const std::string& canonical) const;
    [[nodiscard]] std::vector<ConceptId> find_by_name(const std::string& name) const;
    bool remove(ConceptId id);

    /// Adds a concept unless an equivalent one already exists. Returns the id
    /// of the stored concept (existing or new) and whether it was created.
    std::pair<ConceptId, bool> add_or_merge(Concept conceptRef, double duplicateThreshold = 0.92);

    // --- Relations ----------------------------------------------------------
    Relation& add(Relation relation);
    [[nodiscard]] Relation* find(RelationId id);
    [[nodiscard]] const Relation* find(RelationId id) const;
    bool remove(RelationId id);

    [[nodiscard]] std::vector<RelationId> out_edges(ConceptId from,
                                                    std::optional<RelationKind> kind = std::nullopt) const;
    [[nodiscard]] std::vector<RelationId> in_edges(ConceptId to,
                                                   std::optional<RelationKind> kind = std::nullopt) const;
    [[nodiscard]] std::vector<RelationId> edges_between(ConceptId a, ConceptId b) const;

    /// Breadth-first traversal from a seed concept up to maxDepth hops.
    [[nodiscard]] std::vector<ConceptId> neighbours(ConceptId seed, std::size_t maxDepth = 1,
                                                    std::size_t maxResults = 64) const;

    // --- Hypotheses and evidence -------------------------------------------
    Hypothesis& add(Hypothesis hypothesis);
    [[nodiscard]] Hypothesis* find(HypothesisId id);
    [[nodiscard]] const Hypothesis* find(HypothesisId id) const;
    [[nodiscard]] std::vector<HypothesisId> hypotheses_with_status(
        Hypothesis::Status status) const;

    Evidence& add(Evidence evidence);
    [[nodiscard]] Evidence* find(EvidenceId id);
    [[nodiscard]] const Evidence* find(EvidenceId id) const;

    /// Recomputes a hypothesis confidence from its attached evidence.
    void refresh_hypothesis(HypothesisId id);

    // --- Integrity ----------------------------------------------------------
    [[nodiscard]] std::vector<Contradiction> detect_contradictions() const;
    [[nodiscard]] std::vector<Contradiction> detect_duplicates(double threshold = 0.92) const;

    // --- Introspection ------------------------------------------------------
    [[nodiscard]] std::size_t concept_count() const noexcept { return concepts_.size(); }
    [[nodiscard]] std::size_t relation_count() const noexcept { return relations_.size(); }
    [[nodiscard]] std::size_t hypothesis_count() const noexcept { return hypotheses_.size(); }
    [[nodiscard]] std::size_t evidence_count() const noexcept { return evidence_.size(); }

    [[nodiscard]] std::vector<ConceptId> all_concepts() const;
    [[nodiscard]] std::vector<RelationId> all_relations() const;
    [[nodiscard]] std::vector<HypothesisId> all_hypotheses() const;

    /// Iterates concepts matching a predicate. Used by retrieval and similarity.
    void for_each_concept(const std::function<void(const Concept&)>& fn) const;

    void clear();

private:
    std::size_t maxConcepts_;
    std::uint64_t nextConceptId_{1};
    std::uint64_t nextRelationId_{1};
    std::uint64_t nextHypothesisId_{1};
    std::uint64_t nextEvidenceId_{1};

    std::unordered_map<std::uint64_t, Concept> concepts_;
    std::unordered_map<std::uint64_t, Relation> relations_;
    std::unordered_map<std::uint64_t, Hypothesis> hypotheses_;
    std::unordered_map<std::uint64_t, Evidence> evidence_;

    std::unordered_map<std::string, ConceptId> canonicalIndex_;
    std::unordered_map<std::uint64_t, std::vector<RelationId>> outIndex_;
    std::unordered_map<std::uint64_t, std::vector<RelationId>> inIndex_;
};

}  // namespace nexus
