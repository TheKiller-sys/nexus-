#include "cognitive_atoms/evidence.hpp"

#include "infrastructure/clock.hpp"

#include <algorithm>

namespace nexus {

Evidence Evidence::create(std::string description, Polarity polarity, Kind kind,
                          double strength, Provenance provenance) {
    Evidence e;
    e.id_ = next_id<EvidenceTag>();
    e.description_ = std::move(description);
    e.polarity_ = polarity;
    e.kind_ = kind;
    e.strength_ = std::clamp(strength, 0.0, 1.0);
    e.provenance_ = std::move(provenance);
    e.createdAtMs_ = now_ms();
    return e;
}

void Evidence::add_reference(ConceptId id) {
    if (!id.valid()) return;
    if (std::find(references_.begin(), references_.end(), id) == references_.end()) {
        references_.push_back(id);
    }
}

double Evidence::signed_strength() const noexcept {
    switch (polarity_) {
        case Polarity::Supports: return strength_;
        case Polarity::Refutes: return -strength_;
        case Polarity::Neutral: return 0.0;
    }
    return 0.0;
}

const char* Evidence::polarity_name() const noexcept {
    switch (polarity_) {
        case Polarity::Supports: return "supports";
        case Polarity::Refutes: return "refutes";
        case Polarity::Neutral: return "neutral";
    }
    return "unknown";
}

const char* Evidence::kind_name() const noexcept {
    switch (kind_) {
        case Kind::Observation: return "observation";
        case Kind::Inference: return "inference";
        case Kind::Analogy: return "analogy";
        case Kind::Statistical: return "statistical";
        case Kind::Testimony: return "testimony";
        case Kind::Counterexample: return "counterexample";
    }
    return "unknown";
}

std::string Evidence::to_string() const {
    std::string out = "Evidence(";
    out += id_.str();
    out += ", ";
    out += polarity_name();
    out += "/";
    out += kind_name();
    out += ", w=";
    out += std::to_string(static_cast<int>(strength_ * 100));
    out += ") ";
    out += description_;
    return out;
}

}  // namespace nexus
