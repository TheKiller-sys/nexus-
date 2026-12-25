#pragma once

#include "cognitive_atoms/concept.hpp"
#include "core/types.hpp"
#include "infrastructure/ids.hpp"

#include <string>
#include <vector>

namespace nexus {

/// A rule learned from examples. Unlike the implicit weights of a language
/// model, a NEXUS rule is data: you can read it, count its support, count its
/// refutations and revoke it. That auditability is the point.
class Rule {
public:
    enum class Status {
        Tentative,   ///< supported but refuted at least once
        Supported,   ///< supported and never refuted
        Refuted,     ///< more refutations than support
        Retired,     ///< withdrawn from use
    };

    Rule() = default;

    static Rule create(std::vector<ConceptId> antecedents, ConceptId consequent,
                       Provenance provenance);

    [[nodiscard]] RuleId id() const noexcept { return id_; }
    void set_id(RuleId id) noexcept { id_ = id; }

    [[nodiscard]] const std::vector<ConceptId>& antecedents() const noexcept {
        return antecedents_;
    }
    [[nodiscard]] ConceptId consequent() const noexcept { return consequent_; }

    [[nodiscard]] std::size_t support() const noexcept { return support_; }
    [[nodiscard]] std::size_t refutations() const noexcept { return refutations_; }

    void add_support(std::size_t n = 1) noexcept;
    void add_refutation(std::size_t n = 1) noexcept;

    [[nodiscard]] const Confidence& confidence() const noexcept { return confidence_; }
    Confidence& confidence() noexcept { return confidence_; }

    [[nodiscard]] const Provenance& provenance() const noexcept { return provenance_; }

    [[nodiscard]] Status status() const noexcept;
    [[nodiscard]] const char* status_name() const noexcept;

    /// Recomputes confidence from support/refutations with shrinkage, so a rule
    /// learned from one example does not masquerade as certain.
    void recompute_confidence();

    /// Human-readable form: "perro, gato, caballo => mamifero (3/3)".
    [[nodiscard]] std::string to_string() const;

private:
    RuleId id_;
    std::vector<ConceptId> antecedents_;
    ConceptId consequent_;
    std::size_t support_{0};
    std::size_t refutations_{0};
    Confidence confidence_;
    Provenance provenance_;
};

}  // namespace nexus
