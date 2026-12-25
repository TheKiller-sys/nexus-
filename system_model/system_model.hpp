#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "core/types.hpp"
#include "infrastructure/config.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// Typed edge in a system model. Unlike the free-form RelationKind of the atom
/// store, these edges describe *how a system is wired*: what depends on what,
/// what produces what, what must happen before what.
enum class SystemEdge {
    DependsOn,  ///< A needs B to work
    Produces,   ///< A yields B
    Consumes,   ///< A takes B as input
    Precedes,   ///< A happens before B
    Enables,    ///< A makes B possible
};

[[nodiscard]] const char* to_string(SystemEdge edge) noexcept;

/// One node of the system model: a concept plus its typed neighbours.
struct SystemNode {
    ConceptId self{};
    std::vector<ConceptId> dependsOn;
    std::vector<ConceptId> produces;
    std::vector<ConceptId> consumes;
    std::vector<ConceptId> precedes;
    std::vector<ConceptId> enables;
};

/// A verifiable model of how a set of concepts interact. This is the capability
/// a fixed-weight language model cannot offer: an explicit, inspectable graph of
/// dependencies that answers "what breaks if I change X" and "what do I need
/// before Y" with a traceable chain instead of a plausible sentence.
class SystemModel {
public:
    SystemModel() = default;

    /// Builds a model from the relations already present in the store.
    /// Cause -> Produces, Temporal -> Precedes, PartOf/HasA -> DependsOn,
    /// Implies -> Enables, Associated -> DependsOn (weakest).
    static SystemModel from_atoms(const AtomStore& store, std::size_t maxNodes = 512);

    /// Adds a node explicitly (used when the caller knows the topology).
    void add_node(ConceptId id);
    void add_edge(ConceptId from, ConceptId to, SystemEdge kind, double weight = 1.0);

    [[nodiscard]] bool contains(ConceptId id) const noexcept;
    [[nodiscard]] std::size_t node_count() const noexcept { return nodes_.size(); }
    [[nodiscard]] std::size_t edge_count() const noexcept { return edges_.size(); }

    /// Concepts affected by changing `change`, in topological propagation order.
    /// The changed node itself is not included.
    [[nodiscard]] std::vector<ConceptId> impact_of(ConceptId change) const;

    /// Everything that must hold before `goal` can be reached, in the order it
    /// must happen. The goal itself is not included.
    [[nodiscard]] std::vector<ConceptId> prerequisites_of(ConceptId goal) const;

    /// True when the model contains a dependency cycle.
    [[nodiscard]] bool has_cycle() const;
    [[nodiscard]] std::vector<ConceptId> find_cycle() const;

    /// Human-readable explanation of a node's wiring, e.g.
    /// "suelo_mojado depende de lluvia; suelo_mojado produce resbalón".
    [[nodiscard]] std::string explain(ConceptId node, const AtomStore& store) const;

    /// Topological order of the whole model. Empty when there is a cycle.
    [[nodiscard]] std::vector<ConceptId> topological_order() const;

private:
    [[nodiscard]] const SystemNode* find_node(ConceptId id) const;
    [[nodiscard]] SystemNode* find_node(ConceptId id);
    [[nodiscard]] std::vector<ConceptId> neighbours(ConceptId id, SystemEdge kind) const;

    std::map<std::uint64_t, SystemNode> nodes_;
    std::vector<std::tuple<ConceptId, ConceptId, SystemEdge, double>> edges_;
};

}  // namespace nexus
