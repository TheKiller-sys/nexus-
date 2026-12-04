#include "reasoning_engine/probabilistic.hpp"

#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_set>

namespace nexus {

ProbabilisticReasoner::ProbabilisticReasoner(AtomStore& store, Config config)
    : store_(store), config_(std::move(config)) {}

double ProbabilisticReasoner::prior(ConceptId id) const {
    const Concept* c = store_.find(id);
    if (!c) return 0.1;
    // Confidence is the prior. Concepts with no mass get a low prior so that
    // unsupported beliefs cannot dominate.
    const double base = c->confidence().value;
    const double massFactor = 1.0 - 1.0 / (1.0 + c->confidence().mass);
    return std::clamp(0.2 * base + 0.8 * base * massFactor, 0.05, 0.95);
}

double ProbabilisticReasoner::likelihood(ConceptId hypothesis, ConceptId evidence) const {
    // P(evidence | hypothesis): how strongly the graph links them.
    for (auto rid : store_.edges_between(hypothesis, evidence)) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        return std::clamp(r->weight() * r->confidence().value, 0.01, 0.99);
    }
    // No direct link: use feature similarity as a weak likelihood.
    const Concept* h = store_.find(hypothesis);
    const Concept* e = store_.find(evidence);
    if (h && e) {
        const double sim = h->similarity(*e);
        return std::clamp(0.1 + 0.5 * sim, 0.01, 0.99);
    }
    return 0.1;
}

double ProbabilisticReasoner::posterior(ConceptId hypothesis, ConceptId evidence) const {
    const double pPrior = prior(hypothesis);
    const double pLikelihood = likelihood(hypothesis, evidence);
    const double pEvidence = pLikelihood * pPrior + 0.15 * (1.0 - pPrior);
    if (pEvidence <= 0.0) return pPrior;
    return std::clamp(pLikelihood * pPrior / pEvidence, 0.0, 1.0);
}

Inference ProbabilisticReasoner::propagate(ConceptId start, std::size_t maxDepth) const {
    Inference best;
    best.mode = Inference::Mode::Probabilistic;
    best.rule = "belief_propagation";
    best.premises = {start};
    best.conclusion = start;
    best.confidence = prior(start);
    best.depth = 0;
    best.explanation = "creencia inicial";

    double current = prior(start);
    ConceptId node = start;
    std::unordered_set<std::uint64_t> visited;
    visited.insert(start.value());

    for (std::size_t d = 0; d < maxDepth; ++d) {
        const auto edges = store_.out_edges(node);
        if (edges.empty()) break;

        const Relation* bestEdge = nullptr;
        for (auto rid : edges) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            if (visited.count(r->to().value())) continue;
            if (!bestEdge || r->confidence().value > bestEdge->confidence().value) bestEdge = r;
        }
        if (!bestEdge) break;

        // Damped multiplication: each hop reduces belief.
        current *= bestEdge->confidence().value * 0.9;
        node = bestEdge->to();
        visited.insert(node.value());

        if (current > best.confidence) {
            best.conclusion = node;
            best.confidence = current;
            best.depth = d + 1;
            best.relation = bestEdge->kind();
            const Concept* c = store_.find(node);
            best.explanation = "propagación hasta " + (c ? c->name() : node.str());
        }
    }
    return best;
}

double ProbabilisticReasoner::combine_evidence(ConceptId hypothesis,
                                               const std::vector<ConceptId>& evidence) const {
    // Naive Bayes in log-odds space.
    const double p = prior(hypothesis);
    double logOdds = std::log(p / std::max(1e-9, 1.0 - p));

    for (auto e : evidence) {
        const double l = likelihood(hypothesis, e);
        const double lNot = std::max(1e-6, 1.0 - l);
        logOdds += std::log(l / lNot) * 0.5;  // 0.5 damping for correlated evidence
    }

    const double odds = std::exp(logOdds);
    return odds / (1.0 + odds);
}

std::vector<Inference> ProbabilisticReasoner::rank(const std::vector<ConceptId>& candidates,
                                                   ConceptId evidence, std::size_t limit) const {
    std::vector<Inference> out;
    for (auto cand : candidates) {
        Inference inf;
        inf.mode = Inference::Mode::Probabilistic;
        inf.rule = "bayes_posterior";
        inf.premises = {evidence};
        inf.conclusion = cand;
        inf.confidence = posterior(cand, evidence);
        inf.depth = 1;
        const Concept* c = store_.find(cand);
        inf.explanation = "P(" + std::string(c ? c->name() : "?") + " | evidencia)";
        out.push_back(std::move(inf));
    }
    std::sort(out.begin(), out.end(),
              [](const Inference& a, const Inference& b) { return a.confidence > b.confidence; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

}  // namespace nexus
