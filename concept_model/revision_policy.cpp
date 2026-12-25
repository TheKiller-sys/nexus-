#include "concept_model/revision_policy.hpp"

#include <sstream>

namespace nexus::concept_model {

const char* to_string(RevisionTrigger t) noexcept {
    switch (t) {
        case RevisionTrigger::RecognitionFailure: return "recognition_failure";
        case RevisionTrigger::RecognitionMiss: return "recognition_miss";
        case RevisionTrigger::InferenceContradiction: return "inference_contradiction";
        case RevisionTrigger::BoundaryViolation: return "boundary_violation";
        case RevisionTrigger::TransferFailure: return "transfer_failure";
        case RevisionTrigger::SchemaMismatch: return "schema_mismatch";
        case RevisionTrigger::ExternalAssertion: return "external_assertion";
    }
    return "unknown";
}

const char* to_string(RevisionTarget t) noexcept {
    switch (t) {
        case RevisionTarget::None: return "none";
        case RevisionTarget::Schema: return "schema";
        case RevisionTarget::Recognizer: return "recognizer";
        case RevisionTarget::Inference: return "inference";
        case RevisionTarget::Boundary: return "boundary";
        case RevisionTarget::Mapping: return "mapping";
    }
    return "none";
}

namespace {

int index_of(RevisionTrigger t) {
    switch (t) {
        case RevisionTrigger::RecognitionFailure: return 0;
        case RevisionTrigger::RecognitionMiss: return 1;
        case RevisionTrigger::InferenceContradiction: return 2;
        case RevisionTrigger::BoundaryViolation: return 3;
        case RevisionTrigger::TransferFailure: return 4;
        case RevisionTrigger::SchemaMismatch: return 5;
        case RevisionTrigger::ExternalAssertion: return 6;
    }
    return 0;
}

std::optional<RevisionTrigger> trigger_from_string(const std::string& s) {
    if (s == "recognition_failure") return RevisionTrigger::RecognitionFailure;
    if (s == "recognition_miss") return RevisionTrigger::RecognitionMiss;
    if (s == "inference_contradiction") return RevisionTrigger::InferenceContradiction;
    if (s == "boundary_violation") return RevisionTrigger::BoundaryViolation;
    if (s == "transfer_failure") return RevisionTrigger::TransferFailure;
    if (s == "schema_mismatch") return RevisionTrigger::SchemaMismatch;
    if (s == "external_assertion") return RevisionTrigger::ExternalAssertion;
    return std::nullopt;
}

std::optional<RevisionTarget> target_from_string(const std::string& s) {
    if (s == "none") return RevisionTarget::None;
    if (s == "schema") return RevisionTarget::Schema;
    if (s == "recognizer") return RevisionTarget::Recognizer;
    if (s == "inference") return RevisionTarget::Inference;
    if (s == "boundary") return RevisionTarget::Boundary;
    if (s == "mapping") return RevisionTarget::Mapping;
    return std::nullopt;
}

}  // namespace

RevisionPolicy::RevisionPolicy() {
    // Conservative defaults. A false positive is cheapest to fix by tightening
    // the recognizer; a false negative by recording a boundary. Changing the
    // schema is the last resort.
    targets_[0] = RevisionTarget::Recognizer;   // RecognitionFailure
    targets_[1] = RevisionTarget::Boundary;     // RecognitionMiss
    targets_[2] = RevisionTarget::Inference;    // InferenceContradiction
    targets_[3] = RevisionTarget::Boundary;     // BoundaryViolation
    targets_[4] = RevisionTarget::Mapping;      // TransferFailure
    targets_[5] = RevisionTarget::Schema;       // SchemaMismatch
    targets_[6] = RevisionTarget::None;         // ExternalAssertion
}

void RevisionPolicy::set_target(RevisionTrigger trigger, RevisionTarget target) {
    int i = index_of(trigger);
    targets_[i] = target;
    overridden_[i] = true;
}

RevisionTarget RevisionPolicy::target_for(RevisionTrigger trigger) const {
    return targets_[index_of(trigger)];
}

RevisionDecision RevisionPolicy::decide(RevisionTrigger trigger, double severity) const {
    RevisionDecision d;
    d.target = targets_[index_of(trigger)];

    // A boundary violation with very high severity escalates to the schema: the
    // concept's shape is wrong, not just its edges.
    if (trigger == RevisionTrigger::BoundaryViolation && severity >= schema_threshold_) {
        d.target = RevisionTarget::Schema;
        d.rationale = "boundary violation severity above schema threshold";
        d.confidence_in_decision = severity;
    } else {
        d.rationale = std::string("default policy for trigger '") +
                      nexus::concept_model::to_string(trigger) + "'";
        d.confidence_in_decision = 0.6;
    }

    d.requires_new_version = d.target != RevisionTarget::None;
    return d;
}

std::string RevisionPolicy::to_string() const {
    std::ostringstream os;
    os << "revision_policy\n";
    os << "schema_threshold=" << schema_threshold_ << "\n";
    static const RevisionTrigger all[] = {
        RevisionTrigger::RecognitionFailure,
        RevisionTrigger::RecognitionMiss,
        RevisionTrigger::InferenceContradiction,
        RevisionTrigger::BoundaryViolation,
        RevisionTrigger::TransferFailure,
        RevisionTrigger::SchemaMismatch,
        RevisionTrigger::ExternalAssertion,
    };
    for (auto t : all) {
        os << "target=" << nexus::concept_model::to_string(t) << ';'
           << nexus::concept_model::to_string(target_for(t)) << "\n";
    }
    return os.str();
}

std::optional<RevisionPolicy> RevisionPolicy::from_string(const std::string& s) {
    std::istringstream is(s);
    std::string line;
    if (!std::getline(is, line) || line != "revision_policy") return std::nullopt;

    RevisionPolicy p;
    while (std::getline(is, line)) {
        if (line.rfind("schema_threshold=", 0) == 0) {
            try {
                p.schema_threshold_ = std::stod(line.substr(17));
            } catch (...) {
                return std::nullopt;
            }
        } else if (line.rfind("target=", 0) == 0) {
            std::string body = line.substr(7);
            std::size_t sep = body.find(';');
            if (sep == std::string::npos) return std::nullopt;
            auto trig = trigger_from_string(body.substr(0, sep));
            auto targ = target_from_string(body.substr(sep + 1));
            if (!trig || !targ) return std::nullopt;
            p.set_target(*trig, *targ);
        }
    }
    return p;
}

}  // namespace nexus::concept_model
