#include "system_model/system_model.hpp"

#include "infrastructure/log.hpp"

#include <algorithm>
#include <deque>
#include <functional>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace nexus {

const char* to_string(SystemEdge edge) noexcept {
    switch (edge) {
        case SystemEdge::DependsOn: return "depende de";
        case SystemEdge::Produces: return "produce";
        case SystemEdge::Consumes: return "consume";
        case SystemEdge::Precedes: return "precede a";
        case SystemEdge::Enables: return "habilita";
    }
    return "?";
}

void SystemModel::add_node(ConceptId id) {
    if (!id.valid()) return;
    nodes_.try_emplace(id.value(), SystemNode{id, {}, {}, {}, {}, {}});
}

SystemNode* SystemModel::find_node(ConceptId id) {
    const auto it = nodes_.find(id.value());
    return it == nodes_.end() ? nullptr : &it->second;
}

const SystemNode* SystemModel::find_node(ConceptId id) const {
    const auto it = nodes_.find(id.value());
    return it == nodes_.end() ? nullptr : &it->second;
}

bool SystemModel::contains(ConceptId id) const noexcept {
    return nodes_.find(id.value()) != nodes_.end();
}

void SystemModel::add_edge(ConceptId from, ConceptId to, SystemEdge kind, double weight) {
    if (!from.valid() || !to.valid() || from == to) return;
    add_node(from);
    add_node(to);

    // Do not duplicate the same typed edge.
    for (const auto& [f, t, k, w] : edges_) {
        if (f == from && t == to && k == kind) return;
    }
    edges_.emplace_back(from, to, kind, weight);

    SystemNode* node = find_node(from);
    if (!node) return;
    switch (kind) {
        case SystemEdge::DependsOn: node->dependsOn.push_back(to); break;
        case SystemEdge::Produces: node->produces.push_back(to); break;
        case SystemEdge::Consumes: node->consumes.push_back(to); break;
        case SystemEdge::Precedes: node->precedes.push_back(to); break;
        case SystemEdge::Enables: node->enables.push_back(to); break;
    }
}

SystemModel SystemModel::from_atoms(const AtomStore& store, std::size_t maxNodes) {
    SystemModel model;

    const auto relations = store.all_relations();
    std::size_t used = 0;
    for (auto rid : relations) {
        if (used >= maxNodes) break;
        const Relation* r = store.find(rid);
        if (!r) continue;

        SystemEdge edge;
        switch (r->kind()) {
            case RelationKind::Cause:
            case RelationKind::Effect:
                edge = SystemEdge::Produces;
                break;
            case RelationKind::Temporal:
                edge = SystemEdge::Precedes;
                break;
            case RelationKind::PartOf:
            case RelationKind::HasA:
                edge = SystemEdge::DependsOn;
                break;
            case RelationKind::Implies:
                edge = SystemEdge::Enables;
                break;
            case RelationKind::Associated:
                edge = SystemEdge::DependsOn;
                break;
            default:
                continue;  // IsA, Property, Similar, Opposite are not wiring
        }

        model.add_edge(r->from(), r->to(), edge, r->weight());
        ++used;
    }

    log_debug("system_model", "modelo construido con " + std::to_string(model.node_count()) +
                                  " nodos y " + std::to_string(model.edge_count()) + " aristas");
    return model;
}

std::vector<ConceptId> SystemModel::neighbours(ConceptId id, SystemEdge kind) const {
    const SystemNode* node = find_node(id);
    if (!node) return {};
    switch (kind) {
        case SystemEdge::DependsOn: return node->dependsOn;
        case SystemEdge::Produces: return node->produces;
        case SystemEdge::Consumes: return node->consumes;
        case SystemEdge::Precedes: return node->precedes;
        case SystemEdge::Enables: return node->enables;
    }
    return {};
}

std::vector<ConceptId> SystemModel::impact_of(ConceptId change) const {
    // Forward propagation: changing A affects everything A produces, enables or
    // precedes, plus everything that depends on A.
    std::vector<ConceptId> order;
    std::unordered_set<std::uint64_t> visited;
    visited.insert(change.value());

    std::deque<ConceptId> queue;
    queue.push_back(change);

    // Reverse index for "who depends on me".
    std::unordered_map<std::uint64_t, std::vector<ConceptId>> dependents;
    for (const auto& [f, t, k, w] : edges_) {
        (void)w;
        if (k == SystemEdge::DependsOn || k == SystemEdge::Consumes) {
            dependents[t.value()].push_back(f);
        }
    }

    while (!queue.empty()) {
        const ConceptId current = queue.front();
        queue.pop_front();

        std::vector<ConceptId> next = neighbours(current, SystemEdge::Produces);
        for (auto id : neighbours(current, SystemEdge::Enables)) next.push_back(id);
        for (auto id : neighbours(current, SystemEdge::Precedes)) next.push_back(id);
        if (const auto it = dependents.find(current.value()); it != dependents.end()) {
            for (auto id : it->second) next.push_back(id);
        }

        for (auto id : next) {
            if (!visited.insert(id.value()).second) continue;
            order.push_back(id);
            queue.push_back(id);
        }
    }
    return order;
}

std::vector<ConceptId> SystemModel::prerequisites_of(ConceptId goal) const {
    // Backward traversal: what must hold before goal.
    std::vector<ConceptId> order;
    std::unordered_set<std::uint64_t> visited;
    visited.insert(goal.value());

    std::deque<ConceptId> queue;
    queue.push_back(goal);

    // Reverse index for "what precedes/enables me" and "what produces me".
    std::unordered_map<std::uint64_t, std::vector<ConceptId>> precededBy;
    std::unordered_map<std::uint64_t, std::vector<ConceptId>> producedBy;
    for (const auto& [f, t, k, w] : edges_) {
        (void)w;
        if (k == SystemEdge::Precedes || k == SystemEdge::Enables) {
            precededBy[t.value()].push_back(f);
        }
        if (k == SystemEdge::Produces) {
            producedBy[t.value()].push_back(f);
        }
    }

    while (!queue.empty()) {
        const ConceptId current = queue.front();
        queue.pop_front();

        std::vector<ConceptId> prev = neighbours(current, SystemEdge::DependsOn);
        for (auto id : neighbours(current, SystemEdge::Consumes)) prev.push_back(id);
        if (const auto it = precededBy.find(current.value()); it != precededBy.end()) {
            for (auto id : it->second) prev.push_back(id);
        }
        // A cause is a prerequisite of its effect: lluvia must hold before the
        // ground gets wet, so walk Produces backwards too.
        if (const auto it = producedBy.find(current.value()); it != producedBy.end()) {
            for (auto id : it->second) prev.push_back(id);
        }

        for (auto id : prev) {
            if (!visited.insert(id.value()).second) continue;
            order.push_back(id);
            queue.push_back(id);
        }
    }

    // Reverse so prerequisites come in the order they must happen.
    std::reverse(order.begin(), order.end());
    return order;
}

std::vector<ConceptId> SystemModel::find_cycle() const {
    // DFS with three colours over all typed edges.
    enum class Colour { White, Grey, Black };
    std::unordered_map<std::uint64_t, Colour> colour;
    for (const auto& [id, node] : nodes_) {
        (void)node;
        colour[id] = Colour::White;
    }

    std::vector<ConceptId> stack;
    std::vector<ConceptId> cycle;

    std::function<bool(ConceptId)> visit = [&](ConceptId id) -> bool {
        colour[id.value()] = Colour::Grey;
        stack.push_back(id);

        std::vector<ConceptId> next = neighbours(id, SystemEdge::DependsOn);
        for (auto n : neighbours(id, SystemEdge::Produces)) next.push_back(n);
        for (auto n : neighbours(id, SystemEdge::Consumes)) next.push_back(n);
        for (auto n : neighbours(id, SystemEdge::Precedes)) next.push_back(n);
        for (auto n : neighbours(id, SystemEdge::Enables)) next.push_back(n);

        for (auto n : next) {
            const auto it = colour.find(n.value());
            if (it == colour.end()) continue;
            if (it->second == Colour::Grey) {
                auto from = std::find(stack.begin(), stack.end(), n);
                cycle.assign(from, stack.end());
                cycle.push_back(n);
                return true;
            }
            if (it->second == Colour::White && visit(n)) return true;
        }

        stack.pop_back();
        colour[id.value()] = Colour::Black;
        return false;
    };

    for (const auto& [id, node] : nodes_) {
        (void)node;
        if (colour[id] != Colour::White) continue;
        if (visit(ConceptId{id})) return cycle;
    }
    return {};
}

bool SystemModel::has_cycle() const {
    return !find_cycle().empty();
}

std::vector<ConceptId> SystemModel::topological_order() const {
    std::unordered_map<std::uint64_t, std::size_t> inDegree;
    for (const auto& [id, node] : nodes_) {
        (void)node;
        inDegree[id] = 0;
    }

    // Count incoming edges across every typed relation.
    std::unordered_map<std::uint64_t, std::vector<ConceptId>> outgoing;
    for (const auto& [f, t, k, w] : edges_) {
        (void)k;
        (void)w;
        outgoing[f.value()].push_back(t);
        ++inDegree[t.value()];
    }

    std::deque<ConceptId> ready;
    for (const auto& [id, deg] : inDegree) {
        if (deg == 0) ready.push_back(ConceptId{id});
    }

    std::vector<ConceptId> order;
    while (!ready.empty()) {
        const ConceptId current = ready.front();
        ready.pop_front();
        order.push_back(current);
        for (auto next : outgoing[current.value()]) {
            if (--inDegree[next.value()] == 0) ready.push_back(next);
        }
    }

    if (order.size() != nodes_.size()) return {};  // cycle present
    return order;
}

std::string SystemModel::explain(ConceptId node, const AtomStore& store) const {
    const SystemNode* n = find_node(node);
    if (!n) return "no está en el modelo";

    auto name_of = [&](ConceptId id) -> std::string {
        const Concept* c = store.find(id);
        return c ? c->name() : ("#" + std::to_string(id.value()));
    };

    std::ostringstream out;
    out << name_of(node);

    auto append = [&](const std::vector<ConceptId>& ids, SystemEdge kind) {
        if (ids.empty()) return;
        out << "; " << to_string(kind) << " ";
        for (std::size_t i = 0; i < ids.size(); ++i) {
            if (i) out << ", ";
            out << name_of(ids[i]);
        }
    };

    append(n->dependsOn, SystemEdge::DependsOn);
    append(n->produces, SystemEdge::Produces);
    append(n->consumes, SystemEdge::Consumes);
    append(n->precedes, SystemEdge::Precedes);
    append(n->enables, SystemEdge::Enables);
    return out.str();
}

}  // namespace nexus
