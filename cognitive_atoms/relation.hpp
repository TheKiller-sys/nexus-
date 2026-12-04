#pragma once

#include "cognitive_atoms/concept.hpp"
#include "core/types.hpp"

#include <string>
#include <vector>

namespace nexus {

/// Semantic category of a relation. These are the edges of the knowledge graph.
enum class RelationKind {
    IsA,          ///< taxonomic: dog IS_A animal
    HasA,         ///< meronymic: car HAS_A wheel
    Property,     ///< dog PROPERTY red
    Cause,        ///< rain CAUSE wet_ground
    Effect,       ///< wet_ground EFFECT rain (inverse direction)
    Temporal,     ///< A TEMPORAL B (A before B)
    Spatial,      ///< A SPATIAL B (A near B)
    PartOf,       ///< wheel PART_OF car
    Similar,      ///< dog SIMILAR wolf
    Opposite,     ///< hot OPPOSITE cold
    Implies,      ///< A IMPLIES B (logical entailment)
    Associated,   ///< free association, weakest link
    Custom,       ///< domain specific, named in label
};

[[nodiscard]] const char* to_string(RelationKind kind) noexcept;
[[nodiscard]] std::optional<RelationKind> relation_kind_from_string(const std::string& s);

/// A directed, weighted edge between two concepts.
class Relation {
public:
    Relation() = default;

    static Relation create(ConceptId from, ConceptId to, RelationKind kind,
                           Provenance provenance);

    [[nodiscard]] RelationId id() const noexcept { return id_; }
    void set_id(RelationId id) noexcept { id_ = id; }

    [[nodiscard]] ConceptId from() const noexcept { return from_; }
    [[nodiscard]] ConceptId to() const noexcept { return to_; }

    [[nodiscard]] RelationKind kind() const noexcept { return kind_; }
    void set_kind(RelationKind kind) noexcept { kind_ = kind; }

    [[nodiscard]] const std::string& label() const noexcept { return label_; }
    void set_label(std::string label) { label_ = std::move(label); }

    [[nodiscard]] double weight() const noexcept { return weight_; }
    void set_weight(double w) noexcept { weight_ = w; }

    [[nodiscard]] const Confidence& confidence() const noexcept { return confidence_; }
    Confidence& confidence() noexcept { return confidence_; }

    [[nodiscard]] const Provenance& provenance() const noexcept { return provenance_; }
    void set_provenance(Provenance p) { provenance_ = std::move(p); }

    [[nodiscard]] bool is_symmetric() const noexcept;

    /// True when both relations connect the same concepts with the same kind,
    /// regardless of direction (for symmetric kinds) or respecting direction.
    [[nodiscard]] bool same_edge(const Relation& other) const;

    [[nodiscard]] std::int64_t createdAtMs() const noexcept { return createdAtMs_; }

    [[nodiscard]] std::string to_string() const;

private:
    RelationId id_;
    ConceptId from_;
    ConceptId to_;
    RelationKind kind_{RelationKind::Associated};
    std::string label_;
    double weight_{1.0};
    Confidence confidence_;
    Provenance provenance_;
    std::int64_t createdAtMs_{0};
};

}  // namespace nexus
