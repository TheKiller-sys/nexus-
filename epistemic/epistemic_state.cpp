#include "epistemic/epistemic_state.hpp"

namespace nexus::epistemic {

const char* to_string(EpistemicState state) noexcept {
    switch (state) {
        case EpistemicState::Exploratory: return "exploratory";
        case EpistemicState::Supported: return "supported";
        case EpistemicState::Certified: return "certified";
        case EpistemicState::Refuted: return "refuted";
        case EpistemicState::Disputed: return "disputed";
        case EpistemicState::NotEvaluable: return "not_evaluable";
    }
    return "unknown";
}

const char* to_string(NotEvaluableReason reason) noexcept {
    switch (reason) {
        case NotEvaluableReason::None: return "none";
        case NotEvaluableReason::LackOfExpressiveness: return "lack_of_expressiveness";
        case NotEvaluableReason::Undecidability: return "undecidability";
        case NotEvaluableReason::LackOfResources: return "lack_of_resources";
        case NotEvaluableReason::MissingEvidence: return "missing_evidence";
    }
    return "unknown";
}

bool is_factual(EpistemicState state) noexcept {
    return state == EpistemicState::Certified;
}

bool is_exploratory(EpistemicState state) noexcept {
    return state == EpistemicState::Exploratory || state == EpistemicState::Supported;
}

}  // namespace nexus::epistemic
