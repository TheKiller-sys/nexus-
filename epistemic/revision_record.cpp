#include "epistemic/revision_record.hpp"

namespace nexus::epistemic {

const char* to_string(ComponentKind kind) noexcept {
    switch (kind) {
        case ComponentKind::Schema: return "schema";
        case ComponentKind::Recognizer: return "recognizer";
        case ComponentKind::Inference: return "inference";
        case ComponentKind::Boundary: return "boundary";
        case ComponentKind::Mapping: return "mapping";
        case ComponentKind::RevisionPolicy: return "revision_policy";
    }
    return "unknown";
}

const char* to_string(RevisionCause cause) noexcept {
    switch (cause) {
        case RevisionCause::Creation: return "creation";
        case RevisionCause::NewEvidence: return "new_evidence";
        case RevisionCause::Contradiction: return "contradiction";
        case RevisionCause::Promotion: return "promotion";
        case RevisionCause::Demotion: return "demotion";
        case RevisionCause::Refutation: return "refutation";
        case RevisionCause::DependencyInvalidation: return "dependency_invalidation";
        case RevisionCause::ManualOverride: return "manual_override";
    }
    return "unknown";
}

}  // namespace nexus::epistemic
