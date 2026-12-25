#pragma once

#include "concept_model/schema.hpp"
#include "core/types.hpp"
#include "infrastructure/ids.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nexus::concept_model {

/// What a correspondence between two schemas is claimed to preserve. Declared,
/// never assumed. A mapping that claims Structure but not Derivability cannot
/// be used to carry inferences across.
enum class Preservation {
    Structure,           ///< roles and relations correspond
    Derivability,        ///< inferences transfer: if A derives X, B derives the image of X
    SemanticProperties,  ///< properties deemed meaning-relevant are preserved
};

[[nodiscard]] const char* to_string(Preservation p) noexcept;

/// One role-to-role correspondence inside a mapping.
struct RoleCorrespondence {
    std::string source_role;
    std::string target_role;
};

/// Transfer mapping (Pi). Connects a concept in one context to a concept in
/// another, declaring what survives the trip.
///
/// Invariant: a mapping is a CLAIM. Its `verified` flag records whether the
/// preservation it declares has actually been checked. Transfer must refuse to
/// use an unverified mapping for anything beyond exploration.
class ConceptMapping {
public:
    ConceptMapping() = default;

    [[nodiscard]] static ConceptMapping create(std::string name);

    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    void set_name(std::string n) { name_ = std::move(n); }

    [[nodiscard]] const std::string& source_context() const noexcept { return source_context_; }
    [[nodiscard]] const std::string& target_context() const noexcept { return target_context_; }
    void set_contexts(std::string source, std::string target) {
        source_context_ = std::move(source);
        target_context_ = std::move(target);
    }

    void add_role_correspondence(std::string source_role, std::string target_role);
    [[nodiscard]] const std::vector<RoleCorrespondence>& correspondences() const noexcept {
        return correspondences_;
    }

    /// Declares what this mapping preserves. Multiple flags may be set, but
    /// each must be justified by evidence.
    void declare_preservation(Preservation p);
    [[nodiscard]] bool preserves(Preservation p) const;
    [[nodiscard]] const std::vector<Preservation>& declared() const noexcept {
        return declared_;
    }

    /// Marks the mapping as verified against evidence. Only verified mappings
    /// may carry derivability across contexts.
    void mark_verified(Provenance evidence);
    [[nodiscard]] bool verified() const noexcept { return verified_; }
    [[nodiscard]] const Provenance& verification_provenance() const noexcept {
        return verification_provenance_;
    }

    /// Records a failed verification: the mapping claimed something it cannot
    /// sustain. Kept, not deleted, so the failure is auditable.
    void mark_refuted(std::string reason);
    [[nodiscard]] bool refuted() const noexcept { return refuted_; }
    [[nodiscard]] const std::string& refutation_reason() const noexcept {
        return refutation_reason_;
    }

    /// Maps a role name from source to target. Returns empty if no
    /// correspondence exists — absence is not identity.
    [[nodiscard]] std::optional<std::string> map_role(const std::string& source_role) const;

    [[nodiscard]] std::string to_string() const;
    [[nodiscard]] static std::optional<ConceptMapping> from_string(const std::string& s);

private:
    std::string name_;
    std::string source_context_;
    std::string target_context_;
    std::vector<RoleCorrespondence> correspondences_;
    std::vector<Preservation> declared_;
    bool verified_{false};
    bool refuted_{false};
    std::string refutation_reason_;
    Provenance verification_provenance_;
};

/// A set of mappings attached to a concept.
class MappingSet {
public:
    MappingSet() = default;

    void add(ConceptMapping m);
    [[nodiscard]] const std::vector<ConceptMapping>& mappings() const noexcept { return mappings_; }
    [[nodiscard]] std::size_t size() const noexcept { return mappings_.size(); }
    [[nodiscard]] bool empty() const noexcept { return mappings_.empty(); }

    /// Finds a mapping to a given target context that is verified and preserves
    /// the required property. Returns nullptr if none qualifies.
    [[nodiscard]] const ConceptMapping* find_verified(const std::string& target_context,
                                                      Preservation required) const;

    [[nodiscard]] std::string to_string() const;
    [[nodiscard]] static std::optional<MappingSet> from_string(const std::string& s);

private:
    std::vector<ConceptMapping> mappings_;
};

}  // namespace nexus::concept_model
