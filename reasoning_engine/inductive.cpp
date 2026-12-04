#include "reasoning_engine/inductive.hpp"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace nexus {

InductiveReasoner::InductiveReasoner(AtomStore& store, Config config)
    : store_(store), config_(std::move(config)) {}

std::vector<Inference> InductiveReasoner::generalize(ConceptId cls,
                                                     std::size_t minSupport) const {
    std::vector<Inference> out;

    // Find all instances of cls (concepts with is_a -> cls).
    std::vector<ConceptId> instances;
    for (auto rid : store_.in_edges(cls, RelationKind::IsA)) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        instances.push_back(r->from());
    }
    if (instances.size() < minSupport) return out;

    // Count property targets across instances.
    std::unordered_map<std::uint64_t, std::size_t> propertyCount;
    std::unordered_map<std::uint64_t, std::vector<ConceptId>> propertySupporters;
    for (auto inst : instances) {
        std::unordered_set<std::uint64_t> seen;
        for (auto rid : store_.out_edges(inst, RelationKind::Property)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            if (!seen.insert(r->to().value()).second) continue;
            ++propertyCount[r->to().value()];
            propertySupporters[r->to().value()].push_back(inst);
        }
    }

    for (const auto& [propId, count] : propertyCount) {
        if (count < minSupport) continue;
        const double ratio = static_cast<double>(count) / static_cast<double>(instances.size());
        if (ratio < 0.5) continue;

        Inference inf;
        inf.mode = Inference::Mode::Inductive;
        inf.rule = "property_generalization";
        inf.premises = propertySupporters[propId];
        inf.conclusion = ConceptId(propId);
        inf.relation = RelationKind::Property;
        // Confidence grows with support but never reaches certainty.
        inf.confidence = std::clamp(ratio * (1.0 - 1.0 / (static_cast<double>(count) + 2.0)),
                                    0.0, 0.95);
        inf.depth = 1;
        const Concept* c = store_.find(cls);
        const Concept* p = store_.find(ConceptId(propId));
        inf.explanation = std::string("la mayoría de ") + (c ? c->name() : "?") + " son " +
                          (p ? p->name() : "?") + " (" + std::to_string(count) + "/" +
                          std::to_string(instances.size()) + ")";
        out.push_back(std::move(inf));
    }

    std::sort(out.begin(), out.end(),
              [](const Inference& a, const Inference& b) { return a.confidence > b.confidence; });
    return out;
}

double InductiveReasoner::estimate_property_probability(ConceptId cls, ConceptId property,
                                                        std::size_t& support,
                                                        std::size_t& total) const {
    support = 0;
    total = 0;
    for (auto rid : store_.in_edges(cls, RelationKind::IsA)) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        ++total;
        for (auto prid : store_.out_edges(r->from(), RelationKind::Property)) {
            const Relation* pr = store_.find(prid);
            if (pr && pr->to() == property) {
                ++support;
                break;
            }
        }
    }
    // Laplace smoothing keeps small samples honest.
    return (static_cast<double>(support) + 1.0) / (static_cast<double>(total) + 2.0);
}

std::vector<Inference> InductiveReasoner::induce(std::size_t maxResults) const {
    std::vector<Inference> all;
    for (auto id : store_.all_concepts()) {
        const Concept* c = store_.find(id);
        if (!c) continue;
        if (c->kind() != ConceptKind::Entity) continue;
        auto found = generalize(id, 2);
        for (auto& inf : found) {
            all.push_back(std::move(inf));
        }
    }
    std::sort(all.begin(), all.end(),
              [](const Inference& a, const Inference& b) { return a.confidence > b.confidence; });
    if (all.size() > maxResults) all.resize(maxResults);
    return all;
}

}  // namespace nexus
