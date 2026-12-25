#pragma once

#include "infrastructure/ids.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nexus::concept_model {

/// Type of a role slot in a structural schema. Deliberately small: the schema
/// describes SHAPE, not world ontology. Role types are checked during matching.
enum class RoleType {
    Any,        ///< unconstrained
    Entity,     ///< must resolve to a concept of kind Entity
    Property,   ///< attribute value
    Action,     ///< something that happens
    State,      ///< a condition
    Quantity,   ///< numeric magnitude
    Relation,   ///< an edge between two roles
};

[[nodiscard]] const char* to_string(RoleType t) noexcept;

/// Cardinality constraint on a role.
enum class Cardinality {
    One,        ///< exactly one filler
    Optional,   ///< zero or one
    Many,       ///< one or more
    Any,        ///< zero or more
};

[[nodiscard]] const char* to_string(Cardinality c) noexcept;

/// A named position in the schema. `name` is the identity of the role inside
/// the schema; two schemas with the same role name do not necessarily mean the
/// same thing, which is why schemas are versioned and contextualised.
struct Role {
    std::string name;
    RoleType type{RoleType::Any};
    Cardinality cardinality{Cardinality::One};
    bool required{true};

    friend bool operator==(const Role& a, const Role& b) noexcept {
        return a.name == b.name && a.type == b.type && a.cardinality == b.cardinality &&
               a.required == b.required;
    }
};

/// A constraint that must hold over the fillers of a schema. Constraints are
/// opaque predicates at this layer: the recognizer decides how to evaluate
/// them. Keeping them symbolic lets us serialize and compare schemas without
/// embedding C++ closures.
struct Constraint {
    enum class Kind {
        DistinctFillers,     ///< two roles must not be filled by the same concept
        TypeRestriction,     ///< role filler must have a specific concept kind
        RelationRequired,    ///< a relation of a given kind must connect two roles
        Custom,              ///< named predicate evaluated by the recognizer
    };

    Kind kind{Kind::Custom};
    std::string role_a;
    std::string role_b;
    std::string relation_kind;
    std::string predicate_name;
    std::string description;

    [[nodiscard]] const char* kind_name() const noexcept;
};

/// Structural schema (S). Describes the shape a concept instance must have:
/// which roles exist, what connects them, and what must hold.
///
/// The schema is NOT a definition. It is a recognisable structure that can be
/// matched against instances, partially matched, or fail. It carries no
/// confidence of its own; confidence lives in the epistemic layer.
class ConceptSchema {
public:
    ConceptSchema() = default;

    [[nodiscard]] static ConceptSchema create(std::string name);

    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    void set_name(std::string name) { name_ = std::move(name); }

    [[nodiscard]] const std::string& description() const noexcept { return description_; }
    void set_description(std::string d) { description_ = std::move(d); }

    // --- Roles --------------------------------------------------------------

    /// Adds a role. Returns false if a role with that name already exists.
    bool add_role(Role role);
    bool remove_role(const std::string& name);
    [[nodiscard]] const Role* find_role(const std::string& name) const;
    [[nodiscard]] const std::vector<Role>& roles() const noexcept { return roles_; }

    // --- Constraints --------------------------------------------------------

    void add_constraint(Constraint c);
    [[nodiscard]] const std::vector<Constraint>& constraints() const noexcept {
        return constraints_;
    }

    // --- Structural relations ----------------------------------------------

    /// Declares that role `from` must be connected to role `to` by a relation
    /// of kind `relation_kind`. This is what turns a bag of roles into a shape.
    void add_role_relation(std::string from, std::string to, std::string relation_kind);
    struct RoleRelation {
        std::string from;
        std::string to;
        std::string relation_kind;
    };
    [[nodiscard]] const std::vector<RoleRelation>& role_relations() const noexcept {
        return role_relations_;
    }

    // --- Introspection ------------------------------------------------------

    [[nodiscard]] std::size_t role_count() const noexcept { return roles_.size(); }
    [[nodiscard]] std::size_t required_role_count() const noexcept;
    [[nodiscard]] bool empty() const noexcept { return roles_.empty(); }

    /// Structural signature: stable string derived from roles and relations,
    /// independent of insertion order. Two schemas with the same signature
    /// describe the same shape (not necessarily the same meaning).
    [[nodiscard]] std::string structural_signature() const;

    /// Serialization. Simple, textual, round-trippable.
    [[nodiscard]] std::string to_string() const;
    [[nodiscard]] static std::optional<ConceptSchema> from_string(const std::string& s);

private:
    std::string name_;
    std::string description_;
    std::vector<Role> roles_;
    std::vector<Constraint> constraints_;
    std::vector<RoleRelation> role_relations_;
};

}  // namespace nexus::concept_model
