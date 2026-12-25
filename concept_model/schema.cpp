#include "concept_model/schema.hpp"

#include <algorithm>
#include <sstream>

namespace nexus::concept_model {

const char* to_string(RoleType t) noexcept {
    switch (t) {
        case RoleType::Any: return "any";
        case RoleType::Entity: return "entity";
        case RoleType::Property: return "property";
        case RoleType::Action: return "action";
        case RoleType::State: return "state";
        case RoleType::Quantity: return "quantity";
        case RoleType::Relation: return "relation";
    }
    return "any";
}

const char* to_string(Cardinality c) noexcept {
    switch (c) {
        case Cardinality::One: return "one";
        case Cardinality::Optional: return "optional";
        case Cardinality::Many: return "many";
        case Cardinality::Any: return "any";
    }
    return "one";
}

const char* Constraint::kind_name() const noexcept {
    switch (kind) {
        case Kind::DistinctFillers: return "distinct_fillers";
        case Kind::TypeRestriction: return "type_restriction";
        case Kind::RelationRequired: return "relation_required";
        case Kind::Custom: return "custom";
    }
    return "custom";
}

ConceptSchema ConceptSchema::create(std::string name) {
    ConceptSchema s;
    s.name_ = std::move(name);
    return s;
}

bool ConceptSchema::add_role(Role role) {
    if (find_role(role.name) != nullptr) return false;
    roles_.push_back(std::move(role));
    return true;
}

bool ConceptSchema::remove_role(const std::string& name) {
    auto it = std::find_if(roles_.begin(), roles_.end(), [&](const Role& r) {
        return r.name == name;
    });
    if (it == roles_.end()) return false;
    roles_.erase(it);
    // Drop relations that referenced the removed role.
    role_relations_.erase(
        std::remove_if(role_relations_.begin(),
                       role_relations_.end(),
                       [&](const RoleRelation& rr) { return rr.from == name || rr.to == name; }),
        role_relations_.end());
    return true;
}

const Role* ConceptSchema::find_role(const std::string& name) const {
    for (const auto& r : roles_) {
        if (r.name == name) return &r;
    }
    return nullptr;
}

void ConceptSchema::add_constraint(Constraint c) {
    constraints_.push_back(std::move(c));
}

void ConceptSchema::add_role_relation(std::string from, std::string to, std::string relation_kind) {
    role_relations_.push_back(RoleRelation{std::move(from), std::move(to), std::move(relation_kind)});
}

std::size_t ConceptSchema::required_role_count() const noexcept {
    std::size_t n = 0;
    for (const auto& r : roles_) {
        if (r.required) ++n;
    }
    return n;
}

std::string ConceptSchema::structural_signature() const {
    // Order-independent: sort role descriptors and relation descriptors.
    std::vector<std::string> parts;
    parts.reserve(roles_.size() + role_relations_.size());
    for (const auto& r : roles_) {
        std::string d = "role:" + r.name + ":" + nexus::concept_model::to_string(r.type) + ":" +
                        nexus::concept_model::to_string(r.cardinality) +
                        (r.required ? ":req" : ":opt");
        parts.push_back(std::move(d));
    }
    for (const auto& rr : role_relations_) {
        std::string d = "rel:" + rr.from + "->" + rr.to + ":" + rr.relation_kind;
        parts.push_back(std::move(d));
    }
    std::sort(parts.begin(), parts.end());

    std::string sig;
    for (const auto& p : parts) {
        sig += p;
        sig += '|';
    }
    return sig;
}

std::string ConceptSchema::to_string() const {
    std::ostringstream os;
    os << "schema\n";
    os << "name=" << name_ << "\n";
    os << "desc=" << description_ << "\n";
    for (const auto& r : roles_) {
        os << "role=" << r.name << ';' << nexus::concept_model::to_string(r.type) << ';'
           << nexus::concept_model::to_string(r.cardinality) << ';' << (r.required ? 1 : 0) << "\n";
    }
    for (const auto& c : constraints_) {
        os << "constraint=" << c.kind_name() << ';' << c.role_a << ';' << c.role_b << ';'
           << c.relation_kind << ';' << c.predicate_name << ';' << c.description << "\n";
    }
    for (const auto& rr : role_relations_) {
        os << "rolerel=" << rr.from << ';' << rr.to << ';' << rr.relation_kind << "\n";
    }
    return os.str();
}

namespace {

std::vector<std::string> split_semicolon(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : s) {
        if (ch == ';') {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(ch);
        }
    }
    out.push_back(cur);
    return out;
}

std::optional<RoleType> role_type_from(const std::string& s) {
    if (s == "any") return RoleType::Any;
    if (s == "entity") return RoleType::Entity;
    if (s == "property") return RoleType::Property;
    if (s == "action") return RoleType::Action;
    if (s == "state") return RoleType::State;
    if (s == "quantity") return RoleType::Quantity;
    if (s == "relation") return RoleType::Relation;
    return std::nullopt;
}

std::optional<Cardinality> cardinality_from(const std::string& s) {
    if (s == "one") return Cardinality::One;
    if (s == "optional") return Cardinality::Optional;
    if (s == "many") return Cardinality::Many;
    if (s == "any") return Cardinality::Any;
    return std::nullopt;
}

}  // namespace

std::optional<ConceptSchema> ConceptSchema::from_string(const std::string& s) {
    std::istringstream is(s);
    std::string line;
    if (!std::getline(is, line)) return std::nullopt;
    if (line != "schema") return std::nullopt;

    ConceptSchema out;
    while (std::getline(is, line)) {
        if (line.rfind("name=", 0) == 0) {
            out.name_ = line.substr(5);
        } else if (line.rfind("desc=", 0) == 0) {
            out.description_ = line.substr(5);
        } else if (line.rfind("role=", 0) == 0) {
            auto f = split_semicolon(line.substr(5));
            if (f.size() < 4) return std::nullopt;
            auto t = role_type_from(f[1]);
            auto c = cardinality_from(f[2]);
            if (!t || !c) return std::nullopt;
            Role r;
            r.name = f[0];
            r.type = *t;
            r.cardinality = *c;
            r.required = f[3] == "1";
            out.roles_.push_back(std::move(r));
        } else if (line.rfind("constraint=", 0) == 0) {
            auto f = split_semicolon(line.substr(11));
            if (f.size() < 6) return std::nullopt;
            Constraint c;
            if (f[0] == "distinct_fillers") c.kind = Constraint::Kind::DistinctFillers;
            else if (f[0] == "type_restriction") c.kind = Constraint::Kind::TypeRestriction;
            else if (f[0] == "relation_required") c.kind = Constraint::Kind::RelationRequired;
            else c.kind = Constraint::Kind::Custom;
            c.role_a = f[1];
            c.role_b = f[2];
            c.relation_kind = f[3];
            c.predicate_name = f[4];
            c.description = f[5];
            out.constraints_.push_back(std::move(c));
        } else if (line.rfind("rolerel=", 0) == 0) {
            auto f = split_semicolon(line.substr(8));
            if (f.size() < 3) return std::nullopt;
            out.role_relations_.push_back(RoleRelation{f[0], f[1], f[2]});
        }
    }
    return out;
}

}  // namespace nexus::concept_model
