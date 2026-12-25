#pragma once

#include "concept_model/schema.hpp"
#include "cognitive_atoms/concept.hpp"
#include "core/types.hpp"
#include "infrastructure/ids.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nexus::concept_model {

/// An instance proposed for recognition. It is a small subgraph: a set of
/// concept ids occupying roles, plus the relations between them. The recognizer
/// never sees the whole AtomStore; it sees this.
struct Instance {
    /// Fillers already proposed for each role. The recognizer may re-assign.
    std::map<std::string, std::vector<ConceptId>> role_fillers;

    /// Relations present in the instance: (from, to, relation_kind_label).
    struct Edge {
        ConceptId from;
        ConceptId to;
        std::string relation_kind;
    };
    std::vector<Edge> edges;

    /// Optional: kind of each concept, when the caller knows it. Used by
    /// TypeRestriction constraints. Missing entries are treated as unknown.
    std::map<ConceptId, ConceptKind> kinds;

    /// Optional: named predicates the instance satisfies. Lets callers supply
    /// domain checks without embedding closures.
    std::vector<std::string> satisfied_predicates;

    [[nodiscard]] bool has_filler(const std::string& role) const;
    [[nodiscard]] const std::vector<ConceptId>* fillers(const std::string& role) const;
    [[nodiscard]] bool has_edge(ConceptId from, ConceptId to, const std::string& kind) const;
    [[nodiscard]] bool satisfies(const std::string& predicate) const;
};

/// Three-valued result. This is the single most important type in the concept
/// model: a boolean would force every caller to conflate "not a match" with
/// "cannot tell", and that conflation is exactly what the plan forbids.
enum class MatchResult {
    Match,
    Reject,
    Abstain,
};

[[nodiscard]] const char* to_string(MatchResult r) noexcept;

/// Why the recognizer abstained. Distinguishing these is required: running out
/// of budget is not the same as lacking expressiveness.
enum class AbstainReason {
    None,
    NoEvidence,           ///< instance lacks the fillers needed to decide
    Undecidable,          ///< constraints cannot be evaluated with what we have
    NoResources,          ///< budget exhausted
    OutOfDomain,          ///< instance is outside the schema's declared domain
};

[[nodiscard]] const char* to_string(AbstainReason r) noexcept;

/// Full result of a recognition attempt. Carries enough detail to explain the
/// verdict without re-running the recognizer.
struct RecognitionResult {
    MatchResult result{MatchResult::Abstain};
    AbstainReason reason{AbstainReason::NoEvidence};
    double confidence{0.0};

    /// Roles that were successfully bound, with the chosen filler.
    std::map<std::string, ConceptId> bindings;

    /// Constraints that failed (only meaningful for Reject).
    std::vector<std::string> failed_constraints;

    /// Constraints that could not be evaluated (drives Abstain).
    std::vector<std::string> undecided_constraints;

    /// Human-readable explanation. Never used for logic, only for audit.
    std::string detail;

    [[nodiscard]] bool matched() const noexcept { return result == MatchResult::Match; }
    [[nodiscard]] bool rejected() const noexcept { return result == MatchResult::Reject; }
    [[nodiscard]] bool abstained() const noexcept { return result == MatchResult::Abstain; }
};

/// Recognizer (R). Decides whether an instance instantiates a schema.
///
/// Contract:
///  - Match   : every required role bound, every constraint satisfied.
///  - Reject  : a required role cannot be bound, or a constraint is violated.
///  - Abstain : the instance does not carry enough information to decide, or
///              the recognizer ran out of budget. Abstention is NEVER a
///              disguised reject.
class Recognizer {
public:
    Recognizer() = default;

    explicit Recognizer(ConceptSchema schema);

    [[nodiscard]] const ConceptSchema& schema() const noexcept { return schema_; }
    void set_schema(ConceptSchema s) { schema_ = std::move(s); }

    /// Maximum number of binding attempts before abstaining with NoResources.
    /// Prevents combinatorial explosion on instances with many fillers.
    void set_budget(std::size_t max_attempts) noexcept { budget_ = max_attempts; }
    [[nodiscard]] std::size_t budget() const noexcept { return budget_; }

    /// Recognizes an instance against the schema.
    [[nodiscard]] RecognitionResult recognize(const Instance& instance) const;

    /// Serialization of the recognizer's decision procedure. The schema is
    /// serialized with it so a recognizer is self-contained.
    [[nodiscard]] std::string to_string() const;
    [[nodiscard]] static std::optional<Recognizer> from_string(const std::string& s);

private:
    ConceptSchema schema_;
    std::size_t budget_{4096};
};

}  // namespace nexus::concept_model
