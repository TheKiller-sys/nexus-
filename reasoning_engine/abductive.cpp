#include "reasoning_engine/abductive.hpp"

#include <algorithm>
#include <unordered_map>

namespace nexus {

AbductiveReasoner::AbductiveReasoner(AtomStore& store, Config config)
    : store_(store), config_(std::move(config)) {}

std::vector<Inference> AbductiveReasoner::explain(ConceptId observation,
                                                  std::size_t limit) const {
    std::vector<Inference> out;

    // Direct causes: X -cause-> observation.
    for (auto rid : store_.in_edges(observation, RelationKind::Cause)) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        Inference inf;
        inf.mode = Inference::Mode::Abductive;
        inf.rule = "direct_cause";
        inf.premises = {observation};
        inf.conclusion = r->from();
        inf.relation = RelationKind::Cause;
        inf.confidence = r->confidence().value * 0.9;
        inf.depth = 1;
        const Concept* c = store_.find(r->from());
        const Concept* o = store_.find(observation);
        inf.explanation = (c ? c->name() : "?") + " podría causar " + (o ? o->name() : "?");
        out.push_back(std::move(inf));
    }

    // Indirect causes through is-a: if observation is-a C and Y causes C, Y is
    // a weaker explanation for the observation.
    for (auto rid : store_.out_edges(observation, RelationKind::IsA)) {
        const Relation* isa = store_.find(rid);
        if (!isa) continue;
        for (auto crid : store_.in_edges(isa->to(), RelationKind::Cause)) {
            const Relation* cause = store_.find(crid);
            if (!cause) continue;
            Inference inf;
            inf.mode = Inference::Mode::Abductive;
            inf.rule = "inherited_cause";
            inf.premises = {observation, isa->to()};
            inf.conclusion = cause->from();
            inf.relation = RelationKind::Cause;
            inf.confidence = cause->confidence().value * isa->confidence().value * 0.6;
            inf.depth = 2;
            const Concept* c = store_.find(cause->from());
            inf.explanation = (c ? c->name() : "?") + " causa la clase de la observación";
            out.push_back(std::move(inf));
        }
    }

    std::sort(out.begin(), out.end(),
              [](const Inference& a, const Inference& b) { return a.confidence > b.confidence; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

std::vector<Inference> AbductiveReasoner::best_explanation(
    const std::vector<ConceptId>& observations, std::size_t limit) const {
    std::unordered_map<std::uint64_t, std::pair<double, std::vector<ConceptId>>> candidates;

    for (auto obs : observations) {
        for (const auto& inf : explain(obs, 8)) {
            auto& entry = candidates[inf.conclusion.value()];
            entry.first += inf.confidence;
            entry.second.push_back(obs);
        }
    }

    std::vector<Inference> out;
    for (const auto& [id, entry] : candidates) {
        Inference inf;
        inf.mode = Inference::Mode::Abductive;
        inf.rule = "best_explanation";
        inf.premises = entry.second;
        inf.conclusion = ConceptId(id);
        inf.relation = RelationKind::Cause;
        // Coverage matters: explaining more observations is better, but
        // explaining too many with one cause is suspicious (overfitting).
        const double coverage = static_cast<double>(entry.second.size()) /
                                static_cast<double>(std::max<std::size_t>(1, observations.size()));
        inf.confidence = std::clamp(entry.first / static_cast<double>(entry.second.size()) *
                                        coverage,
                                    0.0, 0.95);
        inf.depth = 1;
        const Concept* c = store_.find(ConceptId(id));
        inf.explanation = "explica " + std::to_string(entry.second.size()) + " observación(es): " +
                          (c ? c->name() : "?");
        out.push_back(std::move(inf));
    }

    std::sort(out.begin(), out.end(),
              [](const Inference& a, const Inference& b) { return a.confidence > b.confidence; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

}  // namespace nexus
