#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "reasoning_engine/deductive.hpp"
#include "reasoning_engine/inductive.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// Epistemic standing of a piece of knowledge. The plan (§3.5) demands that
/// these three never get conflated: a demonstrated fact is not the same as an
/// inferred one, and neither is the same as a working hypothesis.
enum class EpistemicStanding {
    Demonstrated,  ///< direct evidence, repeated observation
    Inferred,      ///< derived from premises by rule
    Hypothetical,  ///< plausible but unverified
};

[[nodiscard]] const char* to_string(EpistemicStanding s) noexcept;

/// One level of the abstraction ladder (§3.2). A concept sits at level 0; its
/// immediate class at 1; the class of the class at 2; and so on. The ladder is
/// what lets the system answer "what is this really?" at different depths.
struct AbstractionLevel {
    ConceptId node;
    std::string name;
    std::size_t level{0};
    double confidence{0.5};
};

/// An invariant extracted from several knowledge atoms (§3.1). Unlike a mere
/// repeated word, an invariant is a *relation shape* that holds across cases:
/// same relation kind, same target, varying source; or same source, varying
/// target; or same relation label across different pairs.
struct Invariant {
    enum class Kind {
        SharedTarget,   ///< X rel Y for many X, same Y
        SharedSource,   ///< X rel Y for many Y, same X
        SharedRelation, ///< same relation label across many pairs
        SharedProperty, ///< many concepts share a feature key
    };

    Kind kind{Kind::SharedTarget};
    RelationKind relation{RelationKind::IsA};
    ConceptId anchor;              ///< the fixed concept (target or source)
    std::vector<ConceptId> varying;///< the concepts that change
    std::string label;             ///< relation label or feature key when relevant
    std::string pattern;           ///< "X es animal"
    std::string explanation;
    std::size_t support{0};
    double confidence{0.0};

    [[nodiscard]] const char* kind_name() const noexcept;
};

/// Result of transferring a principle between domains (§3.3). The plan demands
/// seven things be recorded; if any is missing, the transfer is refused.
struct TransferResult {
    bool applied{false};
    std::string reason;              ///< why it was refused, when applied=false

    // The seven required fields.
    std::string source_structure;    ///< 1. original structure
    std::string fundamental_property;///< 2. the property that carries over
    std::string equivalence;         ///< 3. what maps to what
    std::string differences;         ///< 4. where the domains diverge
    std::string conditions;          ///< 5. when the transfer is valid
    std::string limitations;         ///< 6. where it breaks
    std::string outcome;             ///< 7. what the transfer yields

    double confidence{0.0};
};

/// Validation record for a generalization (§3.5). Every principle carries its
/// own evidence trail so it can be revised or refuted later.
struct PrincipleValidation {
    std::vector<ConceptId> supporting_cases;
    std::vector<ConceptId> counterexamples;
    std::string domain_of_validity;
    std::string application_conditions;
    std::vector<std::string> revision_history;
    EpistemicStanding standing{EpistemicStanding::Hypothetical};
    double confidence{0.0};
    bool refuted{false};
};

/// Generalization engine (§3). It does not duplicate inductive reasoning: it
/// composes it with analogy, semantic memory and discovery to produce
/// invariants, abstraction ladders, cross-domain transfers and validated
/// principles.
class GeneralizationEngine {
public:
    explicit GeneralizationEngine(AtomStore& store, Config config = default_config());

    // --- §3.1 Invariants ----------------------------------------------------
    /// Scans the store for relation shapes shared by several concepts. Returns
    /// invariants ordered by support, strongest first.
    [[nodiscard]] std::vector<Invariant> extract_invariants(
        std::size_t minSupport = 2, std::size_t maxResults = 32) const;

    /// Extracts invariants restricted to one relation kind.
    [[nodiscard]] std::vector<Invariant> extract_invariants_of(
        RelationKind kind, std::size_t minSupport = 2) const;

    // --- §3.2 Abstraction ladder -------------------------------------------
    /// Walks up the is-a chain from `concept`, returning every level. Level 0
    /// is the concept itself. Stops on cycles.
    [[nodiscard]] std::vector<AbstractionLevel> abstraction_ladder(
        ConceptId subject, std::size_t maxDepth = 8) const;

    /// Returns the most general ancestor of `subject` within `maxDepth`.
    [[nodiscard]] std::optional<AbstractionLevel> most_general_ancestor(
        ConceptId subject, std::size_t maxDepth = 8) const;

    /// Given two concepts, finds their least common ancestor. This is what
    /// lets the system answer "what do these have in common?" structurally.
    [[nodiscard]] std::optional<AbstractionLevel> common_ancestor(
        ConceptId a, ConceptId b, std::size_t maxDepth = 8) const;

    // --- §3.3 Cross-domain transfer ----------------------------------------
    /// Attempts to transfer the structure around `source` to `target`. Refuses
    /// when the shapes are incompatible, recording why.
    [[nodiscard]] TransferResult transfer(ConceptId source, ConceptId target) const;

    /// Materializes a validated transfer: copies the relations that define the
    /// shared structural shape from `source` onto `target`, with reduced
    /// confidence and inference provenance. Returns the ids of the relations
    /// created. Refuses (returns empty) when `transfer()` would not apply, so
    /// the structural validation is the gate, not a separate check.
    std::vector<RelationId> materialize_transfer(ConceptId source, ConceptId target);

    // --- §3.4 Principle induction ------------------------------------------
    /// Induces a principle from cases and validates it against the store.
    [[nodiscard]] InducedPrinciple induce_and_validate(
        const std::vector<ObservedCase>& cases) const;

    /// Applies a principle to a subject and returns the validation record that
    /// would result. Used before committing the inference.
    [[nodiscard]] PrincipleValidation validate_application(
        const InducedPrinciple& principle, ConceptId subject) const;

    // --- §3.5 Verification --------------------------------------------------
    /// Refutes a principle by registering counterexamples. A principle with
    /// more refutations than support is marked refuted.
    void refute_principle(InducedPrinciple& principle,
                          const std::vector<ConceptId>& counterexamples) const;

    /// Returns the epistemic standing of an inference based on its provenance
    /// and confidence.
    [[nodiscard]] static EpistemicStanding standing_of(const Inference& inf);

private:
    AtomStore& store_;
    Config config_;
};

}  // namespace nexus
