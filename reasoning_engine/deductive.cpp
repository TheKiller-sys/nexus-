#include "reasoning_engine/deductive.hpp"

#include "infrastructure/log.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>
#include <unordered_set>

namespace nexus {

const char* Inference::mode_name() const noexcept {
    switch (mode) {
        case Mode::Deductive: return "deductive";
        case Mode::Inductive: return "inductive";
        case Mode::Abductive: return "abductive";
        case Mode::Analogical: return "analogical";
        case Mode::Causal: return "causal";
        case Mode::Probabilistic: return "probabilistic";
    }
    return "unknown";
}

void ReasoningChain::recompute() {
    if (steps.empty()) {
        confidence = 0.0;
        valid = false;
        return;
    }
    double product = 1.0;
    for (const auto& s : steps) product *= s.confidence;
    // Soften: a 10-step chain at 0.9 each should not be 0.35.
    const double n = static_cast<double>(steps.size());
    confidence = std::pow(product, 1.0 / std::sqrt(n));
    valid = true;
}

DeductiveReasoner::DeductiveReasoner(AtomStore& store, Config config)
    : store_(store), config_(std::move(config)) {}

ReasoningChain DeductiveReasoner::classify(ConceptId subject, std::size_t maxDepth) const {
    ReasoningChain chain;
    chain.target = subject;

    std::unordered_set<std::uint64_t> visited;
    std::queue<std::pair<ConceptId, std::vector<Inference>>> frontier;
    frontier.emplace(subject, std::vector<Inference>{});

    while (!frontier.empty()) {
        auto [current, path] = frontier.front();
        frontier.pop();
        if (path.size() >= maxDepth) continue;

        for (auto rid : store_.out_edges(current, RelationKind::IsA)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            const ConceptId next = r->to();
            if (!visited.insert(next.value()).second) continue;

            Inference inf;
            inf.mode = Inference::Mode::Deductive;
            inf.rule = "is_a_transitivity";
            inf.premises = {current};
            inf.conclusion = next;
            inf.relation = RelationKind::IsA;
            inf.confidence = r->confidence().value;
            inf.depth = path.size() + 1;
            if (const Concept* c = store_.find(next)) {
                inf.explanation = "es un " + c->name();
            }
            chain.steps.push_back(inf);

            auto nextPath = path;
            nextPath.push_back(inf);
            frontier.emplace(next, std::move(nextPath));
        }
    }

    chain.recompute();
    return chain;
}

std::optional<ReasoningChain> DeductiveReasoner::entails_is_a(ConceptId a, ConceptId b,
                                                              std::size_t maxDepth) const {
    if (a == b) {
        ReasoningChain trivial;
        trivial.target = b;
        trivial.valid = true;
        trivial.confidence = 1.0;
        trivial.summary = "identidad";
        return trivial;
    }

    struct Node {
        ConceptId id;
        std::vector<Inference> path;
    };
    std::unordered_set<std::uint64_t> visited;
    std::queue<Node> queue;
    queue.push({a, {}});
    visited.insert(a.value());

    while (!queue.empty()) {
        Node node = queue.front();
        queue.pop();
        if (node.path.size() >= maxDepth) continue;

        for (auto rid : store_.out_edges(node.id, RelationKind::IsA)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            const ConceptId next = r->to();

            Inference inf;
            inf.mode = Inference::Mode::Deductive;
            inf.rule = "is_a_transitivity";
            inf.premises = {node.id};
            inf.conclusion = next;
            inf.relation = RelationKind::IsA;
            inf.confidence = r->confidence().value;
            inf.depth = node.path.size() + 1;

            auto path = node.path;
            path.push_back(inf);

            if (next == b) {
                ReasoningChain chain;
                chain.steps = std::move(path);
                chain.target = b;
                chain.recompute();
                chain.summary = "cadena is_a verificada";
                return chain;
            }
            if (visited.insert(next.value()).second) {
                queue.push({next, std::move(path)});
            }
        }
    }
    return std::nullopt;
}

std::optional<ReasoningChain> DeductiveReasoner::modus_ponens(ConceptId premise,
                                                              std::size_t maxDepth) const {
    ReasoningChain chain;
    chain.target = premise;

    ConceptId current = premise;
    std::unordered_set<std::uint64_t> visited;
    visited.insert(current.value());

    for (std::size_t depth = 0; depth < maxDepth; ++depth) {
        const auto edges = store_.out_edges(current, RelationKind::Implies);
        if (edges.empty()) break;

        const Relation* best = nullptr;
        for (auto rid : edges) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            if (!best || r->confidence().value > best->confidence().value) best = r;
        }
        if (!best) break;
        if (visited.count(best->to().value())) break;

        Inference inf;
        inf.mode = Inference::Mode::Deductive;
        inf.rule = "modus_ponens";
        inf.premises = {current};
        inf.conclusion = best->to();
        inf.relation = RelationKind::Implies;
        inf.confidence = best->confidence().value;
        inf.depth = depth + 1;
        inf.explanation = "implica";
        chain.steps.push_back(inf);

        current = best->to();
        visited.insert(current.value());
    }

    if (chain.steps.empty()) return std::nullopt;
    chain.target = current;
    chain.recompute();
    chain.summary = "cadena de implicaciones";
    return chain;
}

std::vector<Inference> DeductiveReasoner::materialize(std::size_t maxNew) {
    std::vector<Inference> added;
    const auto concepts = store_.all_concepts();

    for (auto id : concepts) {
        if (added.size() >= maxNew) break;
        const auto chain = classify(id, 4);
        for (const auto& inf : chain.steps) {
            if (added.size() >= maxNew) break;
            if (inf.depth < 2) continue;  // direct edges already exist
            // Materialize only if the edge is not already present.
            bool exists = false;
            for (auto rid : store_.out_edges(inf.premises.front(), RelationKind::IsA)) {
                const Relation* r = store_.find(rid);
                if (r && r->to() == inf.conclusion) {
                    exists = true;
                    break;
                }
            }
            if (exists) continue;

            Relation r = Relation::create(inf.premises.front(), inf.conclusion,
                                          RelationKind::IsA,
                                          Provenance::inference("deductive:materialize"));
            r.confidence() = Confidence::from_evidence(inf.confidence * 2.0, 0.5);
            store_.add(std::move(r));
            added.push_back(inf);
        }
    }

    if (!added.empty()) {
        log_info("deductive", "materializadas " + std::to_string(added.size()) +
                                  " inferencias is_a");
    }
    return added;
}

}  // namespace nexus
