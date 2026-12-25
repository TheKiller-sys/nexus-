#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "reasoning_engine/deductive.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// One observed case for principle induction: subject --relation--> object.
struct ObservedCase {
    ConceptId subject;
    ConceptId object;
    RelationKind relation{RelationKind::IsA};
};

/// A principle induced from several cases: the structure they share, with the
/// parts that vary marked as variables. This is the abstraction step: from
/// "perro es animal", "gato es animal", "caballo es animal" it extracts
/// "X es animal" where X is the variable slot.
struct InducedPrinciple {
    /// Relation shared by every case.
    RelationKind relation{RelationKind::IsA};
    /// Object shared by every case (the invariant). Invalid if the cases do not
    /// share an object, in which case the principle is rejected.
    ConceptId invariant_object;
    /// Subjects that instantiate the principle (the varying part).
    std::vector<ConceptId> instances;
    /// Human-readable form: "X es animal".
    std::string pattern;
    /// Explanation: "3 de 3 casos comparten el objeto: animal".
    std::string explanation;
    /// Support = number of cases that fit the pattern.
    std::size_t support{0};
    /// Confidence with shrinkage: more cases, higher confidence, never 1.0.
    double confidence{0.0};
    /// True when the principle is grounded enough to be used.
    bool valid{false};
};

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

    /// Learns an explicit rule from a set of examples. Each example is a
    /// concept that was observed to have the consequent concept. Returns the
    /// rule, creating it or reinforcing an existing identical one.
    [[nodiscard]] Rule generalize_from_examples(const std::vector<ConceptId>& examples,
                                                ConceptId consequent);

    /// Registers a counterexample: a concept that should have the consequent
    /// but does not. Weakens the matching rule.
    void register_counterexample(const std::vector<ConceptId>& examples, ConceptId consequent);

    /// Induces a principle from a set of observed cases. Finds the object and
    /// relation shared by all cases; the subjects become the varying part. If
    /// the cases do not share an object under a common relation, the returned
    /// principle has valid=false and the reason in the explanation.
    [[nodiscard]] InducedPrinciple induce_principle(
        const std::vector<ObservedCase>& cases) const;

    /// Applies an induced principle to a new subject: does the principle
    /// predict that `subject` relates to the invariant object? Returns the
    /// relation kind when it applies, empty otherwise.
    [[nodiscard]] std::optional<RelationKind> apply_principle(
        const InducedPrinciple& principle, ConceptId subject) const;

private:
    AtomStore& store_;
    Config config_;
};

}  // namespace nexus
