#include "reasoning_engine/causal.hpp"

#include <algorithm>
#include <functional>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace nexus {

CausalReasoner::CausalReasoner(AtomStore& store, Config config)
    : store_(store), config_(std::move(config)) {}

std::vector<CausalPath> CausalReasoner::traverse(ConceptId start, bool forward,
                                                 std::size_t maxDepth,
                                                 std::size_t limit) const {
    struct State {
        ConceptId node;
        std::vector<ConceptId> nodes;
        std::vector<RelationId> edges;
        double strength;
    };

    std::vector<CausalPath> out;
    std::queue<State> queue;
    queue.push({start, {start}, {}, 1.0});
    std::unordered_set<std::uint64_t> visited;
    visited.insert(start.value());

    while (!queue.empty() && out.size() < limit) {
        State s = queue.front();
        queue.pop();
        if (s.nodes.size() > maxDepth) continue;

        const auto edges = forward ? store_.out_edges(s.node, RelationKind::Cause)
                                   : store_.in_edges(s.node, RelationKind::Cause);
        for (auto rid : edges) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            const ConceptId next = forward ? r->to() : r->from();
            if (visited.count(next.value())) continue;
            visited.insert(next.value());

            State ns = s;
            ns.node = next;
            ns.nodes.push_back(next);
            ns.edges.push_back(rid);
            ns.strength = s.strength * r->confidence().value * 0.85;

            CausalPath path;
            path.nodes = ns.nodes;
            path.edges = ns.edges;
            path.strength = ns.strength;
            std::string summary;
            for (std::size_t i = 0; i < ns.nodes.size(); ++i) {
                const Concept* c = store_.find(ns.nodes[i]);
                if (i) summary += forward ? " -> " : " <- ";
                summary += c ? c->name() : ns.nodes[i].str();
            }
            path.summary = summary;
            out.push_back(std::move(path));

            if (ns.nodes.size() < maxDepth) queue.push(std::move(ns));
        }
    }

    std::sort(out.begin(), out.end(),
              [](const CausalPath& a, const CausalPath& b) { return a.strength > b.strength; });
    return out;
}

std::vector<CausalPath> CausalReasoner::effects_of(ConceptId cause, std::size_t maxDepth,
                                                   std::size_t limit) const {
    return traverse(cause, true, maxDepth, limit);
}

std::vector<CausalPath> CausalReasoner::causes_of(ConceptId effect, std::size_t maxDepth,
                                                  std::size_t limit) const {
    return traverse(effect, false, maxDepth, limit);
}

std::vector<ConceptId> CausalReasoner::downstream_of(ConceptId intervened,
                                                     std::size_t maxDepth) const {
    std::vector<ConceptId> out;
    std::unordered_set<std::uint64_t> visited;
    std::queue<std::pair<ConceptId, std::size_t>> queue;
    queue.emplace(intervened, 0);
    visited.insert(intervened.value());

    while (!queue.empty()) {
        auto [node, depth] = queue.front();
        queue.pop();
        if (depth >= maxDepth) continue;
        for (auto rid : store_.out_edges(node, RelationKind::Cause)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            if (visited.insert(r->to().value()).second) {
                out.push_back(r->to());
                queue.emplace(r->to(), depth + 1);
            }
        }
    }
    return out;
}

std::vector<std::vector<ConceptId>> CausalReasoner::detect_cycles() const {
    std::vector<std::vector<ConceptId>> cycles;
    std::unordered_map<std::uint64_t, int> color;  // 0=white 1=gray 2=black
    std::vector<ConceptId> stack;

    std::function<void(ConceptId)> dfs = [&](ConceptId node) {
        color[node.value()] = 1;
        stack.push_back(node);
        for (auto rid : store_.out_edges(node, RelationKind::Cause)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            const ConceptId next = r->to();
            const int c = color[next.value()];
            if (c == 1) {
                // Found a cycle: extract the loop from the stack.
                auto it = std::find(stack.begin(), stack.end(), next);
                if (it != stack.end()) {
                    cycles.emplace_back(it, stack.end());
                }
            } else if (c == 0) {
                dfs(next);
            }
        }
        stack.pop_back();
        color[node.value()] = 2;
    };

    for (auto id : store_.all_concepts()) {
        if (color[id.value()] == 0) dfs(id);
    }
    return cycles;
}

std::vector<Inference> CausalReasoner::infer_causes(std::size_t minSupport) const {
    std::vector<Inference> out;

    // Heuristic: if A is temporally before B and they co-occur in many
    // contexts (associated relations), propose A causes B.
    for (auto rid : store_.all_relations()) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        if (r->kind() != RelationKind::Temporal) continue;

        std::size_t support = 0;
        for (auto arid : store_.out_edges(r->from(), RelationKind::Associated)) {
            const Relation* ar = store_.find(arid);
            if (ar && ar->to() == r->to()) ++support;
        }
        if (support < minSupport) continue;

        Inference inf;
        inf.mode = Inference::Mode::Causal;
        inf.rule = "temporal_precedence";
        inf.premises = {r->from(), r->to()};
        inf.conclusion = r->to();
        inf.relation = RelationKind::Cause;
        inf.confidence = std::clamp(0.4 + 0.1 * static_cast<double>(support), 0.0, 0.8);
        inf.depth = 1;
        const Concept* a = store_.find(r->from());
        const Concept* b = store_.find(r->to());
        inf.explanation = (a ? a->name() : "?") + " precede a " + (b ? b->name() : "?") +
                          " con soporte " + std::to_string(support);
        out.push_back(std::move(inf));
    }
    return out;
}

}  // namespace nexus
