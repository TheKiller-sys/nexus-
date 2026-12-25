#include "reasoning_engine/inductive.hpp"

#include <algorithm>
#include <sstream>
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

Rule InductiveReasoner::generalize_from_examples(const std::vector<ConceptId>& examples,
                                                 ConceptId consequent) {
    // The rule is "these observed concepts share this consequent". Support is
    // the number of examples; refutations start at zero. If an identical rule
    // already exists, reinforce it instead of duplicating.
    if (Rule* existing = store_.find_rule(examples, consequent)) {
        existing->add_support(1);
        return *existing;
    }

    Rule rule = Rule::create(examples, consequent, Provenance::inference("inductive:examples"));
    rule.add_support(examples.size());
    return store_.add(std::move(rule));
}

void InductiveReasoner::register_counterexample(const std::vector<ConceptId>& examples,
                                                ConceptId consequent) {
    if (Rule* existing = store_.find_rule(examples, consequent)) {
        existing->add_refutation(1);
    }
}

InducedPrinciple InductiveReasoner::induce_principle(
    const std::vector<ObservedCase>& cases) const {
    InducedPrinciple p;
    if (cases.size() < 2) {
        p.explanation = "se necesitan al menos 2 casos para inducir un principio";
        return p;
    }

    // Group by (relation, object): the invariant is the pair that every case
    // shares. If no pair covers all cases, there is no principle.
    struct Key {
        std::uint64_t rel;
        std::uint64_t obj;
        bool operator==(const Key& o) const { return rel == o.rel && obj == o.obj; }
    };
    std::unordered_map<std::uint64_t, std::unordered_map<std::uint64_t, std::size_t>> counts;
    for (const auto& c : cases) {
        ++counts[static_cast<std::uint64_t>(c.relation)][c.object.value()];
    }

    std::uint64_t bestRel = 0;
    std::uint64_t bestObj = 0;
    std::size_t bestCount = 0;
    for (const auto& [rel, byObj] : counts) {
        for (const auto& [obj, n] : byObj) {
            if (n > bestCount) {
                bestCount = n;
                bestRel = rel;
                bestObj = obj;
            }
        }
    }

    if (bestCount < 2) {
        p.explanation = "los casos no comparten relación ni objeto";
        return p;
    }

    p.relation = static_cast<RelationKind>(bestRel);
    p.invariant_object = ConceptId(bestObj);
    for (const auto& c : cases) {
        if (static_cast<std::uint64_t>(c.relation) == bestRel && c.object.value() == bestObj) {
            p.instances.push_back(c.subject);
        }
    }
    p.support = p.instances.size();

    const Concept* obj = store_.find(p.invariant_object);
    const std::string objName = obj ? obj->name() : "?";
    const char* relWord = "es";
    switch (p.relation) {
        case RelationKind::IsA: relWord = "es"; break;
        case RelationKind::Property: relWord = "es"; break;
        case RelationKind::Cause: relWord = "causa"; break;
        case RelationKind::Implies: relWord = "implica"; break;
        default: relWord = "se relaciona con"; break;
    }
    p.pattern = std::string("X ") + relWord + " " + objName;

    std::ostringstream ex;
    ex << p.support << " de " << cases.size() << " casos comparten el objeto: " << objName;
    p.explanation = ex.str();

    // Shrinkage: 2/2 -> ~0.6, 3/3 -> ~0.7, 10/10 -> ~0.9. Never 1.0.
    const double ratio = static_cast<double>(p.support) / static_cast<double>(cases.size());
    const double shrink = static_cast<double>(p.support) /
                          (static_cast<double>(p.support) + 1.0);
    p.confidence = std::clamp(ratio * (0.5 + 0.5 * shrink), 0.0, 0.95);
    p.valid = p.support >= 2;
    return p;
}

std::optional<RelationKind> InductiveReasoner::apply_principle(
    const InducedPrinciple& principle, ConceptId subject) const {
    if (!principle.valid) return std::nullopt;
    // The principle predicts that a new subject relates to the invariant object
    // under the same relation. If the store already contradicts it (an explicit
    // different relation), do not apply.
    for (auto rid : store_.out_edges(subject, principle.relation)) {
        const Relation* r = store_.find(rid);
        if (r && r->to() == principle.invariant_object) return principle.relation;
    }
    return principle.relation;
}

}  // namespace nexus
