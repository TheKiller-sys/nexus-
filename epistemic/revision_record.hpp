#pragma once

#include "core/types.hpp"
#include "epistemic/epistemic_state.hpp"
#include "epistemic/knowledge_version.hpp"
#include "infrastructure/ids.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace nexus::epistemic {

/// Which component of a concept a piece of knowledge belongs to. Promotion and
/// revision are tracked PER COMPONENT: a concept may have its recognizer
/// certified while its transfer mappings are still exploratory.
enum class ComponentKind {
    Schema,        ///< S
    Recognizer,    ///< R
    Inference,     ///< I
    Boundary,      ///< B
    Mapping,       ///< Pi
    RevisionPolicy ///< Rev
};

[[nodiscard]] const char* to_string(ComponentKind kind) noexcept;

/// Why a revision happened. Recorded verbatim; never inferred after the fact.
enum class RevisionCause {
    Creation,
    NewEvidence,
    Contradiction,
    Promotion,
    Demotion,
    Refutation,
    DependencyInvalidation,
    ManualOverride,
};

[[nodiscard]] const char* to_string(RevisionCause cause) noexcept;

/// Immutable record of one revision. Every revision of any knowledge object
/// produces exactly one of these. The record is the audit trail: it says what
/// changed, why, on what evidence, and what it invalidated.
struct RevisionRecord {
    KnowledgeVersion version;              ///< the version this record CREATED
    KnowledgeVersion previous;             ///< the version it replaced (invalid for creation)
    RevisionCause cause{RevisionCause::Creation};
    std::string reason;                    ///< human-readable justification
    TraceId trace;                         ///< cognitive operation that triggered it
    std::vector<ConceptId> evidence;       ///< evidence atoms supporting the change
    std::vector<ComponentKind> changed_components;
    std::vector<KnowledgeVersion> invalidated_versions;  ///< downstream versions revoked
    std::vector<KnowledgeVersion> preserved_versions;    ///< independent proofs kept
    std::int64_t timestampMs{0};

    [[nodiscard]] bool is_creation() const noexcept { return cause == RevisionCause::Creation; }
};

}  // namespace nexus::epistemic
