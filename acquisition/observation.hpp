#pragma once

#include "concept_model/recognizer.hpp"
#include "core/types.hpp"
#include "infrastructure/ids.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nexus::acquisition {

/// A raw observation fed into the acquisition cycle. This is the only input
/// the system receives: no labels, no schema, no concept. Just structure.
///
/// An observation is a small labelled-free graph: nodes (concept ids with
/// kinds) and edges (typed relations). The cycle's job is to find what is
/// common across observations.
struct Observation {
    ConceptId id;
    Provenance provenance;

    struct Node {
        ConceptId id;
        ConceptKind kind{ConceptKind::Entity};
        std::string label;  ///< surface form, for diagnostics only
    };
    std::vector<Node> nodes;

    struct Edge {
        ConceptId from;
        ConceptId to;
        std::string relation_kind;
    };
    std::vector<Edge> edges;

    /// Optional: named predicates true of this observation as a whole.
    std::vector<std::string> predicates;

    std::int64_t observedAtMs{0};

    [[nodiscard]] const Node* node(ConceptId c) const;
    [[nodiscard]] std::size_t node_count() const noexcept { return nodes.size(); }
    [[nodiscard]] std::size_t edge_count() const noexcept { return edges.size(); }
};

/// A structural pattern found across observations. This is NOT a frequency
/// count: it records a shape (roles + relations) that recurs, and the
/// observations that support it.
struct StructuralPattern {
    /// Canonical description of the shape, order-independent.
    std::string shape_signature;

    /// Roles discovered in the pattern, in canonical order.
    struct DiscoveredRole {
        std::string name;
        ConceptKind kind{ConceptKind::Entity};
        std::size_t occurrences{0};
    };
    std::vector<DiscoveredRole> roles;

    struct DiscoveredRelation {
        std::string from_role;
        std::string to_role;
        std::string relation_kind;
        std::size_t occurrences{0};
    };
    std::vector<DiscoveredRelation> relations;

    /// Observations that exhibit this pattern.
    std::vector<ConceptId> supporting_observations;

    /// Observations that ALMOST exhibit it (one edge missing, one role
    /// unbound). These are what generate negative cases and boundaries.
    std::vector<ConceptId> near_miss_observations;

    /// How many distinct observations were examined in total. Without this, a
    /// pattern with 2 supports out of 2 looks identical to 2 out of 200.
    std::size_t total_examined{0};

    /// Structural support: fraction of examined observations that exhibit the
    /// shape. This is reported, never used alone as a verdict.
    [[nodiscard]] double structural_support() const;

    /// True when the pattern has at least one negative/near-miss case. A
    /// pattern with no near-misses has not been tested against alternatives.
    [[nodiscard]] bool has_contrast() const noexcept { return !near_miss_observations.empty(); }
};

}  // namespace nexus::acquisition
