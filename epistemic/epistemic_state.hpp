#pragma once

#include <string>

namespace nexus::epistemic {

/// Epistemic standing of a knowledge object. This is deliberately richer than
/// a boolean "true/false": the system must be able to say "I do not know" and
/// "I cannot evaluate this" without collapsing them into "false".
enum class EpistemicState {
    /// Candidate knowledge. Lives in the exploratory ledger. Never treated as
    /// fact by certification.
    Exploratory,

    /// Backed by evidence but not certified. Can be promoted later.
    Supported,

    /// Certified by the verification kernel. Only the kernel may assign this.
    Certified,

    /// Actively refuted by evidence or by the kernel.
    Refuted,

    /// Two kernel versions (or two procedences) disagree. Both provenances are
    /// preserved; neither is silently preferred.
    Disputed,

    /// The system cannot decide. The reason lives in NotEvaluableReason.
    NotEvaluable,
};

/// Why a knowledge object could not be evaluated. Distinguishing these is a
/// hard requirement: "I lack expressiveness" is not "it is undecidable" and
/// neither is "I ran out of budget".
enum class NotEvaluableReason {
    None,
    LackOfExpressiveness,  ///< the fragment cannot state the claim
    Undecidability,        ///< the claim is outside the decidable fragment
    LackOfResources,       ///< budget exhausted before a verdict
    MissingEvidence,       ///< no evidence available to decide
};

[[nodiscard]] const char* to_string(EpistemicState state) noexcept;
[[nodiscard]] const char* to_string(NotEvaluableReason reason) noexcept;

/// True when the state is allowed to be consumed by certification as fact.
[[nodiscard]] bool is_factual(EpistemicState state) noexcept;

/// True when the state belongs to the exploratory ledger.
[[nodiscard]] bool is_exploratory(EpistemicState state) noexcept;

}  // namespace nexus::epistemic
