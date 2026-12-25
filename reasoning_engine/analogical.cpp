#include "reasoning_engine/analogical.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace nexus {

AnalogicalReasoner::AnalogicalReasoner(AtomStore& store, Config config)
    : store_(store), config_(std::move(config)) {}

double AnalogicalReasoner::structural_signature(ConceptId id) const {
    // Signature: ratio of outgoing relation kinds weighted by degree. Two
    // concepts with the same "shape" of relations are structural analogues.
    const auto out = store_.out_edges(id);
    if (out.empty()) return 0.0;
    std::unordered_map<int, std::size_t> kinds;
    for (auto rid : out) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        ++kinds[static_cast<int>(r->kind())];
    }
    // Entropy of the kind distribution: high entropy = diverse relations.
    double total = static_cast<double>(out.size());
    double entropy = 0.0;
    for (const auto& [k, count] : kinds) {
        const double p = static_cast<double>(count) / total;
        if (p > 0.0) entropy -= p * std::log2(p);
    }
    return entropy;
}

std::vector<Analogy> AnalogicalReasoner::find_analogies(ConceptId source, std::size_t limit,
                                                        double minSimilarity) const {
    std::vector<Analogy> out;
    const Concept* base = store_.find(source);
    if (!base) return out;

    const double baseSig = structural_signature(source);
    std::unordered_set<std::uint64_t> neighbours;
    for (auto n : store_.neighbours(source, 2, 64)) neighbours.insert(n.value());

    store_.for_each_concept([&](const Concept& c) {
        if (c.id() == source) return;
        if (c.kind() != base->kind()) return;

        const double featureSim = c.similarity(*base);
        const double sig = structural_signature(c.id());
        const double sigSim = (baseSig > 0.0 && sig > 0.0)
                                  ? 1.0 - std::abs(baseSig - sig) / std::max(baseSig, sig)
                                  : 0.0;
        // Prefer non-neighbours: analogies between distant regions of the graph
        // are more informative than between siblings.
        const double distanceBonus = neighbours.count(c.id().value()) ? 0.0 : 0.15;
        const double score = std::clamp(0.6 * featureSim + 0.4 * sigSim + distanceBonus, 0.0, 1.0);
        if (score < minSimilarity) return;

        Analogy a;
        a.source = source;
        a.target = c.id();
        a.similarity = score;
        // Relations present in source but absent in target are transferable.
        for (auto rid : store_.out_edges(source)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            bool present = false;
            for (auto trid : store_.out_edges(c.id(), r->kind())) {
                const Relation* tr = store_.find(trid);
                if (tr && tr->to() == r->to()) {
                    present = true;
                    break;
                }
            }
            if (!present) a.transferable.emplace_back(r->kind(), r->to());
        }
        a.explanation = base->name() + " ~ " + c.name() + " (sim=" +
                        std::to_string(static_cast<int>(score * 100)) + "%)";
        out.push_back(std::move(a));
    });

    std::sort(out.begin(), out.end(),
              [](const Analogy& a, const Analogy& b) { return a.similarity > b.similarity; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

std::vector<Inference> AnalogicalReasoner::transfer(ConceptId source, ConceptId target) const {
    std::vector<Inference> out;
    const Concept* s = store_.find(source);
    const Concept* t = store_.find(target);
    if (!s || !t) return out;

    const double baseSim = t->similarity(*s);
    if (baseSim < 0.2) return out;

    for (auto rid : store_.out_edges(source)) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        // Do not transfer taxonomic identity: that would be wrong.
        if (r->kind() == RelationKind::IsA) continue;

        bool present = false;
        for (auto trid : store_.out_edges(target, r->kind())) {
            const Relation* tr = store_.find(trid);
            if (tr && tr->to() == r->to()) {
                present = true;
                break;
            }
        }
        if (present) continue;

        Inference inf;
        inf.mode = Inference::Mode::Analogical;
        inf.rule = "analogical_transfer";
        inf.premises = {source, target};
        inf.conclusion = r->to();
        inf.relation = r->kind();
        // Transfer confidence is discounted: analogy is suggestive, not proof.
        inf.confidence = baseSim * r->confidence().value * 0.7;
        inf.depth = 1;
        inf.explanation = "transferido de " + s->name() + " a " + t->name() + " por analogía";
        out.push_back(std::move(inf));
    }
    return out;
}

std::vector<RelationId> AnalogicalReasoner::apply_transfer(ConceptId source, ConceptId target,
                                                          double minSimilarity) {
    std::vector<RelationId> created;
    const Concept* s = store_.find(source);
    const Concept* t = store_.find(target);
    if (!s || !t || source == target) return created;

    const double similarity = t->similarity(*s);
    if (similarity < minSimilarity) return created;

    for (auto rid : store_.out_edges(source)) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        // Never transfer taxonomic identity: it would be a category error.
        if (r->kind() == RelationKind::IsA) continue;

        // Skip if the target already has this exact edge.
        bool present = false;
        for (auto trid : store_.out_edges(target, r->kind())) {
            const Relation* tr = store_.find(trid);
            if (tr && tr->to() == r->to()) {
                present = true;
                break;
            }
        }
        if (present) continue;

        // Skip if the relation would contradict something already stored.
        bool contradicts = false;
        for (auto trid : store_.out_edges(target, RelationKind::Opposite)) {
            const Relation* tr = store_.find(trid);
            if (tr && tr->to() == r->to()) {
                contradicts = true;
                break;
            }
        }
        if (contradicts) continue;

        Relation transferred = Relation::create(
            target, r->to(), r->kind(),
            Provenance::inference("analogical:transfer from #" +
                                  std::to_string(source.value())));
        transferred.set_label(r->label());
        // Discounted: an analogy is suggestive, not proof.
        transferred.confidence() = Confidence::from_evidence(similarity * 0.8 * 2.0, 0.0);
        transferred.confidence().value = std::clamp(similarity * 0.8, 0.0, 0.95);
        created.push_back(store_.add(std::move(transferred)).id());
    }
    return created;
}

std::vector<Inference> AnalogicalReasoner::solve_analogy(ConceptId a, ConceptId b, ConceptId c,
                                                         std::size_t limit) const {
    std::vector<Inference> out;
    const Concept* ca = store_.find(a);
    const Concept* cb = store_.find(b);
    const Concept* cc = store_.find(c);
    if (!ca || !cb || !cc) return out;

    // Find relations from a to b.
    std::vector<RelationKind> kinds;
    for (auto rid : store_.edges_between(a, b)) {
        const Relation* r = store_.find(rid);
        if (r) kinds.push_back(r->kind());
    }
    if (kinds.empty()) return out;

    // Look for targets of c with the same relation kind.
    for (auto kind : kinds) {
        for (auto rid : store_.out_edges(c, kind)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            Inference inf;
            inf.mode = Inference::Mode::Analogical;
            inf.rule = "proportional_analogy";
            inf.premises = {a, b, c};
            inf.conclusion = r->to();
            inf.relation = kind;
            inf.confidence = r->confidence().value * 0.75;
            inf.depth = 1;
            inf.explanation = ca->name() + ":" + cb->name() + " :: " + cc->name() + ":?";
            out.push_back(std::move(inf));
        }
    }

    std::sort(out.begin(), out.end(),
              [](const Inference& x, const Inference& y) { return x.confidence > y.confidence; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

}  // namespace nexus
