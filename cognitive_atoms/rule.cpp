#include "cognitive_atoms/rule.hpp"

#include <algorithm>
#include <sstream>

namespace nexus {

Rule Rule::create(std::vector<ConceptId> antecedents, ConceptId consequent,
                  Provenance provenance) {
    Rule r;
    r.antecedents_ = std::move(antecedents);
    r.consequent_ = consequent;
    r.provenance_ = std::move(provenance);
    r.confidence_ = Confidence::from_evidence(0.0, 0.0);
    return r;
}

void Rule::add_support(std::size_t n) noexcept {
    support_ += n;
    recompute_confidence();
}

void Rule::add_refutation(std::size_t n) noexcept {
    refutations_ += n;
    recompute_confidence();
}

Rule::Status Rule::status() const noexcept {
    if (support_ == 0 && refutations_ == 0) return Status::Tentative;
    if (refutations_ > support_) return Status::Refuted;
    if (refutations_ > 0) return Status::Tentative;
    return Status::Supported;
}

const char* Rule::status_name() const noexcept {
    switch (status()) {
        case Status::Tentative: return "tentativa";
        case Status::Supported: return "respaldada";
        case Status::Refuted: return "refutada";
        case Status::Retired: return "retirada";
    }
    return "?";
}

void Rule::recompute_confidence() {
    // Shrinkage: confidence approaches 1 with support but never reaches it, and
    // each refutation pulls it down. With 3/3 the rule lands around 0.8, which
    // is honest: three examples are not a proof.
    const double total = static_cast<double>(support_ + refutations_);
    if (total <= 0.0) {
        confidence_.value = 0.5;
        confidence_.mass = 0.0;
        return;
    }
    const double ratio = static_cast<double>(support_) / total;
    const double shrink = total / (total + 1.0);
    confidence_.value = std::clamp(0.5 + (ratio - 0.5) * shrink, 0.0, 1.0);
    confidence_.mass = total;
}

std::string Rule::to_string() const {
    std::ostringstream out;
    out << "regla(";
    for (std::size_t i = 0; i < antecedents_.size(); ++i) {
        if (i) out << ", ";
        out << "#" << antecedents_[i].value();
    }
    out << " => #" << consequent_.value() << ") " << support_ << "/"
        << (support_ + refutations_) << " [" << status_name() << "]";
    return out.str();
}

}  // namespace nexus
