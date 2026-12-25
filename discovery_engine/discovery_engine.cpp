#include "discovery_engine/discovery_engine.hpp"

#include "infrastructure/log.hpp"

#include <algorithm>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace nexus {

DiscoveryEngine::DiscoveryEngine(AtomStore& store, ReasoningEngine& reasoning, Config config)
    : store_(store), reasoning_(reasoning), config_(std::move(config)) {}

double DiscoveryEngine::novelty_of(ConceptId id) const {
    const Concept* c = store_.find(id);
    if (!c) return 1.0;

    // Novelty = inverse of how well-connected the concept is, tempered by how
    // many similar concepts already exist.
    const auto out = store_.out_edges(id);
    const auto in = store_.in_edges(id);
    const double degree = static_cast<double>(out.size() + in.size());
    const double connectivity = 1.0 - 1.0 / (1.0 + degree);

    double maxSim = 0.0;
    store_.for_each_concept([&](const Concept& other) {
        if (other.id() == id) return;
        if (other.kind() != c->kind()) return;
        maxSim = std::max(maxSim, c->similarity(other));
    });

    return std::clamp((1.0 - connectivity) * 0.6 + (1.0 - maxSim) * 0.4, 0.0, 1.0);
}

Combination DiscoveryEngine::recombine(ConceptId a, ConceptId b) const {
    Combination combo;
    combo.sources = {a, b};

    const Concept* ca = store_.find(a);
    const Concept* cb = store_.find(b);
    if (!ca || !cb) {
        combo.rationale = "conceptos no encontrados";
        return combo;
    }

    combo.label = ca->name() + "-" + cb->name();

    // Inherit relations that do not conflict: same kind, different targets.
    std::unordered_set<std::uint64_t> targetsA;
    for (auto rid : store_.out_edges(a)) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        targetsA.insert(r->to().value());
        // Skip taxonomic inheritance: a blend is not automatically a subtype.
        if (r->kind() == RelationKind::IsA) continue;
        combo.inherited.emplace_back(r->kind(), r->to());
    }
    for (auto rid : store_.out_edges(b)) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        if (r->kind() == RelationKind::IsA) continue;
        if (targetsA.count(r->to().value())) continue;
        combo.inherited.emplace_back(r->kind(), r->to());
    }

    // Coherence: how compatible the two parents are. Blending opposites or
    // unrelated kinds produces incoherent ideas.
    const double sim = ca->similarity(*cb);
    const double kindBonus = ca->kind() == cb->kind() ? 0.2 : 0.0;
    combo.coherence = std::clamp(sim + kindBonus, 0.0, 1.0);

    // Novelty: a blend of similar things is obvious; a blend of distant things
    // is novel but may be nonsense.
    combo.novelty = std::clamp((1.0 - sim) * 0.8 + 0.1, 0.0, 1.0);

    combo.rationale = "combinación de " + ca->name() + " y " + cb->name() + " (coherencia " +
                      std::to_string(static_cast<int>(combo.coherence * 100)) + "%, novedad " +
                      std::to_string(static_cast<int>(combo.novelty * 100)) + "%)";
    return combo;
}

std::vector<Pattern> DiscoveryEngine::find_patterns(std::size_t minSupport,
                                                    std::size_t limit) const {
    // Group concepts by (relation kind, target). A group with enough members is
    // a pattern: "these things all share this property/relation".
    std::unordered_map<std::uint64_t, std::vector<ConceptId>> groups;
    std::unordered_map<std::uint64_t, std::pair<RelationKind, ConceptId>> meta;

    for (auto rid : store_.all_relations()) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        if (r->kind() == RelationKind::Associated) continue;
        const std::uint64_t key = r->to().value() * 17 + static_cast<std::uint64_t>(r->kind());
        groups[key].push_back(r->from());
        meta[key] = {r->kind(), r->to()};
    }

    std::vector<Pattern> out;
    for (const auto& [key, members] : groups) {
        if (members.size() < minSupport) continue;
        const auto& [kind, target] = meta[key];
        Pattern p;
        p.members = members;
        p.kind = kind;
        p.support = static_cast<double>(members.size());
        p.strength = std::min(1.0, static_cast<double>(members.size()) / 10.0);
        const Concept* t = store_.find(target);
        p.description = std::to_string(members.size()) + " conceptos comparten " +
                        nexus::to_string(kind) + " hacia " + (t ? t->name() : target.str());
        out.push_back(std::move(p));
    }

    std::sort(out.begin(), out.end(),
              [](const Pattern& a, const Pattern& b) { return a.support > b.support; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

std::vector<Hypothesis> DiscoveryEngine::generate_hypotheses(std::size_t limit) {
    std::vector<Hypothesis> out;
    const double noveltyThreshold = config_.get_double("discovery.novelty_threshold", 0.55);

    // Hypotheses from patterns: "all members of this group also share X".
    for (const auto& pattern : find_patterns(3, 6)) {
        if (pattern.members.size() < 3) continue;

        // Look for a property shared by most members but not by the target.
        std::unordered_map<std::uint64_t, std::size_t> propCount;
        for (auto m : pattern.members) {
            for (auto rid : store_.out_edges(m, RelationKind::Property)) {
                const Relation* r = store_.find(rid);
                if (r) ++propCount[r->to().value()];
            }
        }
        for (const auto& [propId, count] : propCount) {
            if (count < pattern.members.size() * 3 / 4) continue;
            Hypothesis h = Hypothesis::create(
                "los miembros del grupo comparten la propiedad " + ConceptId(propId).str(),
                Provenance::synthesis("discovery:pattern"));
            for (auto m : pattern.members) h.add_subject(m);
            h.add_object(ConceptId(propId));
            h.set_novelty(std::clamp(0.5 + 0.1 * static_cast<double>(count), 0.0, 1.0));
            h.confidence() = Confidence::from_evidence(static_cast<double>(count), 0.5);
            out.push_back(std::move(h));
            if (out.size() >= limit) break;
        }
        if (out.size() >= limit) break;
    }

    // Hypotheses from analogies: transferable relations become proposals.
    for (auto id : store_.all_concepts()) {
        if (out.size() >= limit) break;
        const Concept* c = store_.find(id);
        if (!c || c->kind() != ConceptKind::Entity) continue;
        if (novelty_of(id) < noveltyThreshold) continue;

        for (const auto& analogy : reasoning_.analogical().find_analogies(id, 1, 0.55)) {
            for (const auto& [kind, target] : analogy.transferable) {
                if (kind == RelationKind::IsA) continue;
                Hypothesis h = Hypothesis::create(
                    "por analogía con " + c->name() + ", podría tener la relación " +
                        nexus::to_string(kind),
                    Provenance::synthesis("discovery:analogy"));
                h.add_subject(analogy.target);
                h.add_object(target);
                h.set_novelty(analogy.similarity * 0.8);
                h.confidence() = Confidence::from_evidence(analogy.similarity * 2.0, 1.0);
                out.push_back(std::move(h));
                if (out.size() >= limit) break;
            }
            if (out.size() >= limit) break;
        }
    }

    for (auto& h : out) store_.add(std::move(h));
    // Re-read ids from the store to return valid handles.
    std::vector<Hypothesis> stored;
    for (auto id : store_.all_hypotheses()) {
        const Hypothesis* h = store_.find(id);
        if (h && h->provenance().source == Provenance::Source::Synthesis) {
            stored.push_back(*h);
        }
    }
    std::sort(stored.begin(), stored.end(),
              [](const Hypothesis& a, const Hypothesis& b) { return a.score() > b.score(); });
    if (stored.size() > limit) stored.resize(limit);
    log_info("discovery_engine", "generadas " + std::to_string(stored.size()) + " hipótesis");
    return stored;
}

std::vector<Combination> DiscoveryEngine::hidden_associations(std::size_t limit) const {
    std::vector<Combination> out;
    const auto concepts = store_.all_concepts();

    // BFS from each concept: concepts at distance 2-3 with no direct edge are
    // hidden associations.
    for (auto start : concepts) {
        if (out.size() >= limit) break;
        std::unordered_map<std::uint64_t, std::size_t> dist;
        std::queue<std::pair<ConceptId, std::size_t>> queue;
        queue.emplace(start, 0);
        dist[start.value()] = 0;

        while (!queue.empty()) {
            auto [node, depth] = queue.front();
            queue.pop();
            if (depth >= 3) continue;
            for (auto n : store_.neighbours(node, 1, 32)) {
                if (dist.count(n.value())) continue;
                dist[n.value()] = depth + 1;
                queue.emplace(n, depth + 1);
            }
        }

        for (const auto& [otherId, d] : dist) {
            if (d < 2) continue;
            if (!store_.edges_between(start, ConceptId(otherId)).empty()) continue;

            Combination combo;
            combo.sources = {start, ConceptId(otherId)};
            const Concept* a = store_.find(start);
            const Concept* b = store_.find(ConceptId(otherId));
            if (!a || !b) continue;
            combo.label = a->name() + " ~ " + b->name();
            combo.novelty = std::clamp(static_cast<double>(d) / 4.0, 0.0, 1.0);
            combo.coherence = a->similarity(*b);
            combo.rationale = "conectados por " + std::to_string(d) +
                              " pasos sin relación directa";
            out.push_back(std::move(combo));
            if (out.size() >= limit) break;
        }
    }

    std::sort(out.begin(), out.end(), [](const Combination& a, const Combination& b) {
        return a.novelty * a.coherence > b.novelty * b.coherence;
    });
    return out;
}

std::vector<Hypothesis> DiscoveryEngine::explore(std::size_t maxHypotheses) {
    const std::size_t cap = static_cast<std::size_t>(
        config_.get_int("discovery.max_hypotheses", 32));
    return generate_hypotheses(std::min(maxHypotheses, cap));
}

ConceptId DiscoveryEngine::materialize(const Combination& combination) {
    // A combination is only worth materializing if it is coherent enough and
    // has at least two parents to inherit from.
    if (combination.sources.size() < 2) return ConceptId{};
    if (combination.coherence < 0.4) {
        log_debug("discovery_engine", "combinación descartada: coherencia baja " +
                                          std::to_string(combination.coherence));
        return ConceptId{};
    }

    const Concept* a = store_.find(combination.sources[0]);
    const Concept* b = store_.find(combination.sources[1]);
    if (!a || !b) return ConceptId{};

    // Refuse to blend concepts that already sit in unrelated branches: an
    // "animal ~ software" blend is noise, not discovery.
    bool shareSuperclass = false;
    for (auto rid : store_.out_edges(a->id(), RelationKind::IsA)) {
        const Relation* ra = store_.find(rid);
        if (!ra) continue;
        for (auto rid2 : store_.out_edges(b->id(), RelationKind::IsA)) {
            const Relation* rb = store_.find(rid2);
            if (rb && rb->to() == ra->to()) {
                shareSuperclass = true;
                break;
            }
        }
        if (shareSuperclass) break;
    }

    Concept blend = Concept::create(combination.label, ConceptKind::Composite,
                                    Provenance::inference("discovery:materialize"));
    blend.set_canonical(canonicalize(combination.label));
    blend.add_feature("lex:" + canonicalize(combination.label), 1.0);
    blend.add_feature("blend:" + a->canonical(), 0.6);
    blend.add_feature("blend:" + b->canonical(), 0.6);
    blend.confidence() = Confidence::from_evidence(combination.coherence * 2.0, 0.0);
    blend.confidence().value = std::clamp(combination.coherence, 0.0, 0.9);
    blend.add_part(a->id());
    blend.add_part(b->id());

    auto [id, created] = store_.add_or_merge(std::move(blend), 0.98);
    if (!created) {
        log_debug("discovery_engine", "la combinación ya existía");
        return id;
    }

    // Inherit the common superclass when the parents share one. This is the
    // only IsA we allow: a blend of two siblings is still a sibling.
    if (shareSuperclass) {
        for (auto rid : store_.out_edges(a->id(), RelationKind::IsA)) {
            const Relation* ra = store_.find(rid);
            if (!ra) continue;
            for (auto rid2 : store_.out_edges(b->id(), RelationKind::IsA)) {
                const Relation* rb = store_.find(rid2);
                if (rb && rb->to() == ra->to()) {
                    Relation r = Relation::create(id, ra->to(), RelationKind::IsA,
                                                  Provenance::inference("discovery:blend"));
                    r.confidence() = Confidence::from_evidence(combination.coherence, 0.0);
                    store_.add(std::move(r));
                    break;
                }
            }
        }
    }

    // Inherit the relations the combination marked as compatible.
    for (const auto& [kind, target] : combination.inherited) {
        if (!target.valid()) continue;
        bool present = false;
        for (auto rid : store_.out_edges(id, kind)) {
            const Relation* r = store_.find(rid);
            if (r && r->to() == target) {
                present = true;
                break;
            }
        }
        if (present) continue;

        Relation r = Relation::create(id, target, kind, Provenance::inference("discovery:blend"));
        r.confidence() = Confidence::from_evidence(combination.coherence, 0.0);
        store_.add(std::move(r));
    }

    log_info("discovery_engine", "concepto compuesto materializado: " + combination.label);
    return id;
}

}  // namespace nexus
