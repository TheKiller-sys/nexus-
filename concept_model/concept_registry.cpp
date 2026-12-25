#include "concept_model/concept_registry.hpp"

#include <algorithm>

namespace nexus::concept_model {

void ConceptRegistry::put(const ConceptObject& obj) {
    ConceptId anchor = obj.anchor();
    reindex(anchor, obj.schema());
    by_anchor_[anchor] = obj;
}

void ConceptRegistry::reindex(ConceptId anchor, const ConceptSchema& schema) {
    // Remove stale entries for this anchor before re-adding.
    for (auto& [sig, ids] : by_signature_) {
        ids.erase(std::remove(ids.begin(), ids.end(), anchor), ids.end());
    }
    for (auto& [role, ids] : by_role_) {
        ids.erase(std::remove(ids.begin(), ids.end(), anchor), ids.end());
    }

    const std::string sig = schema.structural_signature();
    auto& sig_ids = by_signature_[sig];
    if (std::find(sig_ids.begin(), sig_ids.end(), anchor) == sig_ids.end()) {
        sig_ids.push_back(anchor);
    }

    for (const auto& r : schema.roles()) {
        auto& role_ids = by_role_[r.name];
        if (std::find(role_ids.begin(), role_ids.end(), anchor) == role_ids.end()) {
            role_ids.push_back(anchor);
        }
    }
}

const ConceptObject* ConceptRegistry::find(ConceptId anchor) const {
    auto it = by_anchor_.find(anchor);
    if (it == by_anchor_.end()) return nullptr;
    return &it->second;
}

std::vector<ConceptId> ConceptRegistry::all() const {
    std::vector<ConceptId> out;
    out.reserve(by_anchor_.size());
    for (const auto& [id, _] : by_anchor_) out.push_back(id);
    return out;
}

std::vector<ConceptId> ConceptRegistry::by_signature(const std::string& signature) const {
    auto it = by_signature_.find(signature);
    if (it == by_signature_.end()) return {};
    return it->second;
}

std::vector<ConceptId> ConceptRegistry::by_role(const std::string& role_name) const {
    auto it = by_role_.find(role_name);
    if (it == by_role_.end()) return {};
    return it->second;
}

std::vector<ConceptId> ConceptRegistry::by_role_type(const std::string& role_name,
                                                     RoleType type) const {
    std::vector<ConceptId> out;
    auto it = by_role_.find(role_name);
    if (it == by_role_.end()) return out;
    for (ConceptId id : it->second) {
        const ConceptObject* c = find(id);
        if (c == nullptr) continue;
        const Role* r = c->schema().find_role(role_name);
        if (r == nullptr) continue;
        if (r->type == type || r->type == RoleType::Any) out.push_back(id);
    }
    return out;
}

}  // namespace nexus::concept_model
