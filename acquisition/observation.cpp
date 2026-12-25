#include "acquisition/observation.hpp"

namespace nexus::acquisition {

const Observation::Node* Observation::node(ConceptId c) const {
    for (const auto& n : nodes) {
        if (n.id == c) return &n;
    }
    return nullptr;
}

double StructuralPattern::structural_support() const {
    if (total_examined == 0) return 0.0;
    return static_cast<double>(supporting_observations.size()) /
           static_cast<double>(total_examined);
}

}  // namespace nexus::acquisition
