#include "cognitive_atoms/hypothesis.hpp"

#include "infrastructure/clock.hpp"

#include <algorithm>

namespace nexus {

Hypothesis Hypothesis::create(std::string statement, Provenance provenance) {
    Hypothesis h;
    h.id_ = next_id<HypothesisTag>();
    h.statement_ = std::move(statement);
    h.provenance_ = std::move(provenance);
    h.createdAtMs_ = now_ms();
    h.confidence_.value = 0.5;
    return h;
}

const char* Hypothesis::status_name() const noexcept {
    switch (status_) {
        case Status::Proposed: return "proposed";
        case Status::UnderReview: return "under_review";
        case Status::Supported: return "supported";
        case Status::Rejected: return "rejected";
        case Status::Confirmed: return "confirmed";
        case Status::Superseded: return "superseded";
    }
    return "unknown";
}

void Hypothesis::add_subject(ConceptId id) {
    if (!id.valid()) return;
    if (std::find(subjects_.begin(), subjects_.end(), id) == subjects_.end()) {
        subjects_.push_back(id);
    }
}

void Hypothesis::add_object(ConceptId id) {
    if (!id.valid()) return;
    if (std::find(objects_.begin(), objects_.end(), id) == objects_.end()) {
        objects_.push_back(id);
    }
}

void Hypothesis::add_evidence(EvidenceId id) {
    if (!id.valid()) return;
    if (std::find(evidence_.begin(), evidence_.end(), id) == evidence_.end()) {
        evidence_.push_back(id);
    }
}

void Hypothesis::add_alternative(HypothesisId id) {
    if (!id.valid() || id == id_) return;
    if (std::find(alternatives_.begin(), alternatives_.end(), id) == alternatives_.end()) {
        alternatives_.push_back(id);
    }
}

double Hypothesis::score() const noexcept {
    if (status_ == Status::Rejected || status_ == Status::Superseded) {
        return 0.0;
    }
    const double evidence_boost = 1.0 + std::min(confidence_.mass, 10.0) / 20.0;
    double s = confidence_.value * evidence_boost * (0.7 + 0.3 * novelty_);
    if (status_ == Status::Confirmed) s *= 1.3;
    if (status_ == Status::Supported) s *= 1.1;
    return s;
}

std::string Hypothesis::to_string() const {
    std::string out = "Hypothesis(";
    out += id_.str();
    out += ", ";
    out += status_name();
    out += ", conf=";
    out += std::to_string(static_cast<int>(confidence_.value * 100));
    out += "%, novel=";
    out += std::to_string(static_cast<int>(novelty_ * 100));
    out += "%) ";
    out += statement_;
    return out;
}

}  // namespace nexus
