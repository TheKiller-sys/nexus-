#include "cognitive_atoms/relation.hpp"

#include "infrastructure/clock.hpp"

#include <unordered_map>

namespace nexus {

const char* to_string(RelationKind kind) noexcept {
    switch (kind) {
        case RelationKind::IsA: return "is_a";
        case RelationKind::HasA: return "has_a";
        case RelationKind::Property: return "property";
        case RelationKind::Cause: return "cause";
        case RelationKind::Effect: return "effect";
        case RelationKind::Temporal: return "temporal";
        case RelationKind::Spatial: return "spatial";
        case RelationKind::PartOf: return "part_of";
        case RelationKind::Similar: return "similar";
        case RelationKind::Opposite: return "opposite";
        case RelationKind::Implies: return "implies";
        case RelationKind::Associated: return "associated";
        case RelationKind::Custom: return "custom";
    }
    return "unknown";
}

std::optional<RelationKind> relation_kind_from_string(const std::string& s) {
    static const std::unordered_map<std::string, RelationKind> table = {
        {"is_a", RelationKind::IsA},
        {"has_a", RelationKind::HasA},
        {"property", RelationKind::Property},
        {"cause", RelationKind::Cause},
        {"effect", RelationKind::Effect},
        {"temporal", RelationKind::Temporal},
        {"spatial", RelationKind::Spatial},
        {"part_of", RelationKind::PartOf},
        {"similar", RelationKind::Similar},
        {"opposite", RelationKind::Opposite},
        {"implies", RelationKind::Implies},
        {"associated", RelationKind::Associated},
        {"custom", RelationKind::Custom},
    };
    auto it = table.find(s);
    if (it == table.end()) return std::nullopt;
    return it->second;
}

Relation Relation::create(ConceptId from, ConceptId to, RelationKind kind,
                          Provenance provenance) {
    Relation r;
    r.id_ = next_id<RelationTag>();
    r.from_ = from;
    r.to_ = to;
    r.kind_ = kind;
    r.provenance_ = std::move(provenance);
    r.createdAtMs_ = now_ms();
    r.confidence_.value = 0.5;
    return r;
}

bool Relation::is_symmetric() const noexcept {
    switch (kind_) {
        case RelationKind::Similar:
        case RelationKind::Opposite:
        case RelationKind::Associated:
        case RelationKind::Spatial:
            return true;
        default:
            return false;
    }
}

bool Relation::same_edge(const Relation& other) const {
    if (kind_ != other.kind_) return false;
    if (from_ == other.from_ && to_ == other.to_) return true;
    if (is_symmetric() && from_ == other.to_ && to_ == other.from_) return true;
    return false;
}

std::string Relation::to_string() const {
    std::string out = "Relation(";
    out += from_.str();
    out += " -";
    out += nexus::to_string(kind_);
    out += "-> ";
    out += to_.str();
    out += ")";
    return out;
}

}  // namespace nexus
