#pragma once

#include "concept_model/schema.hpp"
#include "core/types.hpp"
#include "infrastructure/ids.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nexus::concept_model {

/// Classification of an inference outcome. This is the type that prevents the
/// system from silently turning hypotheses into facts: `Hypothesis` and
/// `Unknown` are distinct from `Derived`.
enum class InferenceOutcome {
    Derived,     ///< consequence follows from the schema and the bindings
    Hypothesis,  ///< plausible but not entailed
    Unknown,     ///< cannot be determined
    Inapplicable ///< preconditions not met; rule did not fire
};

[[nodiscard]] const char* to_string(InferenceOutcome o) noexcept;

/// A single consequence produced by a rule.
struct Consequence {
    std::string predicate;          ///< what is claimed
    std::vector<ConceptId> about;   ///< concepts the claim is about
    InferenceOutcome outcome{InferenceOutcome::Unknown};
    std::string justification;      ///< why this follows
    std::vector<std::string> conditions_used;  ///< which preconditions fired
};

/// An inference rule (I). Bound to a schema: it only fires when the schema
/// matched. Preconditions are explicit; a rule that cannot check its
/// preconditions must report Inapplicable, not guess.
///
/// Rules are declarative and serializable. They do not contain C++ closures:
/// the engine interprets the symbolic preconditions. That keeps inference
/// inspectable and reproducible.
class InferenceRule {
public:
    InferenceRule() = default;

    [[nodiscard]] static InferenceRule create(std::string name);

    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    void set_name(std::string n) { name_ = std::move(n); }

    [[nodiscard]] const std::string& description() const noexcept { return description_; }
    void set_description(std::string d) { description_ = std::move(d); }

    // --- Preconditions ------------------------------------------------------

    /// Requires that a role be bound in the recognition result.
    void require_bound_role(std::string role);

    /// Requires that a relation exist between two bound roles.
    void require_relation(std::string from_role, std::string to_role, std::string relation_kind);

    /// Requires that a named predicate be satisfied by the instance.
    void require_predicate(std::string predicate);

    /// Requires that the recognition result be a Match (default true). Setting
    /// this false lets a rule fire on abstention, which is rarely correct and
    /// must be explicit.
    void require_match(bool value) noexcept { pre_.require_match = value; }

    // --- Production ---------------------------------------------------------

    /// The consequence this rule produces when it fires.
    void set_consequence(std::string predicate, std::string justification);

    /// Roles whose fillers become the subject of the consequence.
    void set_consequence_subjects(std::vector<std::string> roles);

    // --- Evaluation ---------------------------------------------------------

    struct Preconditions {
        std::vector<std::string> bound_roles;
        struct RelationReq {
            std::string from_role;
            std::string to_role;
            std::string relation_kind;
        };
        std::vector<RelationReq> relations;
        std::vector<std::string> predicates;
        bool require_match{true};
    };

    [[nodiscard]] const Preconditions& preconditions() const noexcept { return pre_; }
    [[nodiscard]] const std::string& consequence_predicate() const noexcept {
        return consequence_predicate_;
    }
    [[nodiscard]] const std::string& consequence_justification() const noexcept {
        return consequence_justification_;
    }
    [[nodiscard]] const std::vector<std::string>& consequence_subjects() const noexcept {
        return consequence_subjects_;
    }

    /// Applies the rule to a recognition result and instance. Returns a
    /// Consequence whose outcome says exactly what happened.
    [[nodiscard]] Consequence apply(const struct RecognitionResult& recognition,
                                    const struct Instance& instance) const;

    [[nodiscard]] std::string to_string() const;
    [[nodiscard]] static std::optional<InferenceRule> from_string(const std::string& s);

private:
    std::string name_;
    std::string description_;
    Preconditions pre_;
    std::string consequence_predicate_;
    std::string consequence_justification_;
    std::vector<std::string> consequence_subjects_;
};

/// A set of rules attached to a concept. Ordered; the engine applies them in
/// insertion order so results are reproducible.
class InferenceSet {
public:
    InferenceSet() = default;

    void add(InferenceRule rule);
    [[nodiscard]] const std::vector<InferenceRule>& rules() const noexcept { return rules_; }
    [[nodiscard]] std::size_t size() const noexcept { return rules_.size(); }
    [[nodiscard]] bool empty() const noexcept { return rules_.empty(); }

    /// Applies every rule. Returns one Consequence per rule that did not report
    /// Inapplicable, preserving order.
    [[nodiscard]] std::vector<Consequence> derive(const struct RecognitionResult& recognition,
                                                  const struct Instance& instance) const;

    [[nodiscard]] std::string to_string() const;
    [[nodiscard]] static std::optional<InferenceSet> from_string(const std::string& s);

private:
    std::vector<InferenceRule> rules_;
};

}  // namespace nexus::concept_model
