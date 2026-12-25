#pragma once

#include "concept_model/boundary.hpp"
#include "concept_model/inference.hpp"
#include "concept_model/mapping.hpp"
#include "concept_model/recognizer.hpp"
#include "concept_model/schema.hpp"
#include "core/types.hpp"
#include "epistemic/knowledge_version.hpp"
#include "infrastructure/ids.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus::concept_model {

/// What kind of contradiction triggered a revision. The policy decides which
/// component to touch; the handler must NOT assume.
enum class RevisionTrigger {
    RecognitionFailure,    ///< recognizer accepted a non-instance
    RecognitionMiss,       ///< recognizer rejected a real instance
    InferenceContradiction,///< a derived consequence was refuted
    BoundaryViolation,     ///< a counterexample appeared
    TransferFailure,       ///< a mapping failed to preserve what it claimed
    SchemaMismatch,        ///< the structural schema does not fit the data
    ExternalAssertion,     ///< a human or system asserted something conflicting
};

[[nodiscard]] const char* to_string(RevisionTrigger t) noexcept;

/// Which component the policy decides to revise. `None` is a legitimate answer:
/// sometimes the right response is to record evidence and change nothing.
enum class RevisionTarget {
    None,
    Schema,
    Recognizer,
    Inference,
    Boundary,
    Mapping,
};

[[nodiscard]] const char* to_string(RevisionTarget t) noexcept;

/// Decision produced by the revision policy.
struct RevisionDecision {
    RevisionTarget target{RevisionTarget::None};
    std::string rationale;
    bool requires_new_version{false};
    double confidence_in_decision{0.0};
};

/// Revision policy (Rev). Maps a trigger to a target component.
///
/// The default policy is deliberately conservative: it prefers revising the
/// boundary (recording the exception) over revising the schema (changing what
/// the concept means). Revising the schema is the most destructive action and
/// requires the strongest evidence.
class RevisionPolicy {
public:
    RevisionPolicy();

    /// Sets the target for a trigger. Overrides the default.
    void set_target(RevisionTrigger trigger, RevisionTarget target);
    [[nodiscard]] RevisionTarget target_for(RevisionTrigger trigger) const;

    /// Minimum severity a counterexample must have before the policy is willing
    /// to revise the schema instead of just recording the boundary.
    void set_schema_revision_threshold(double severity) noexcept {
        schema_threshold_ = severity;
    }
    [[nodiscard]] double schema_revision_threshold() const noexcept { return schema_threshold_; }

    /// Decides what to revise given a trigger and the observed severity.
    [[nodiscard]] RevisionDecision decide(RevisionTrigger trigger, double severity) const;

    [[nodiscard]] std::string to_string() const;
    [[nodiscard]] static std::optional<RevisionPolicy> from_string(const std::string& s);

private:
    static constexpr int kTriggerCount = 7;
    RevisionTarget targets_[kTriggerCount];
    bool overridden_[kTriggerCount]{};
    double schema_threshold_{0.8};
};

}  // namespace nexus::concept_model
