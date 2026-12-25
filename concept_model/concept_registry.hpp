#pragma once

#include "concept_model/concept_object.hpp"
#include "core/types.hpp"
#include "epistemic/epistemic_store.hpp"
#include "infrastructure/ids.hpp"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace nexus::concept_model {

/// Index of concepts by structural signature and by role name. Exists so that
/// composition and counterexample search do not have to scan every concept.
class ConceptRegistry {
public:
    ConceptRegistry() = default;

    /// Registers the latest version of a concept. Older versions stay in the
    /// caller's history, not here: the registry always points at "current".
    void put(const ConceptObject& obj);

    [[nodiscard]] const ConceptObject* find(ConceptId anchor) const;
    [[nodiscard]] std::vector<ConceptId> all() const;

    /// Concepts whose structural signature equals the given one. This is how
    /// shape-based retrieval works without scanning everything.
    [[nodiscard]] std::vector<ConceptId> by_signature(const std::string& signature) const;

    /// Concepts that declare a role with this exact name.
    [[nodiscard]] std::vector<ConceptId> by_role(const std::string& role_name) const;

    /// Concepts whose schema can bind a role of this name AND type.
    [[nodiscard]] std::vector<ConceptId> by_role_type(const std::string& role_name,
                                                      RoleType type) const;

    [[nodiscard]] std::size_t size() const noexcept { return by_anchor_.size(); }

private:
    void reindex(ConceptId anchor, const ConceptSchema& schema);

    std::map<ConceptId, ConceptObject> by_anchor_;
    std::unordered_map<std::string, std::vector<ConceptId>> by_signature_;
    std::unordered_map<std::string, std::vector<ConceptId>> by_role_;
};

}  // namespace nexus::concept_model
