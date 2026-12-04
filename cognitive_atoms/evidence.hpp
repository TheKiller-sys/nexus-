#pragma once

#include "cognitive_atoms/concept.hpp"
#include "core/types.hpp"

#include <string>
#include <vector>

namespace nexus {

/// A single piece of evidence supporting or refuting a hypothesis.
class Evidence {
public:
    enum class Polarity {
        Supports,
        Refutes,
        Neutral,
    };

    enum class Kind {
        Observation,   ///< something the system perceived
        Inference,     ///< a derived conclusion used as support
        Analogy,       ///< support from a structurally similar case
        Statistical,   ///< support from frequency or correlation
        Testimony,     ///< asserted by the user
        Counterexample ///< an explicit case that breaks the hypothesis
    };

    Evidence() = default;

    static Evidence create(std::string description, Polarity polarity, Kind kind,
                           double strength, Provenance provenance);

    [[nodiscard]] EvidenceId id() const noexcept { return id_; }
    void set_id(EvidenceId id) noexcept { id_ = id; }

    [[nodiscard]] const std::string& description() const noexcept { return description_; }
    [[nodiscard]] Polarity polarity() const noexcept { return polarity_; }
    [[nodiscard]] Kind kind() const noexcept { return kind_; }
    [[nodiscard]] double strength() const noexcept { return strength_; }
    void set_strength(double s) noexcept { strength_ = s; }

    [[nodiscard]] const std::vector<ConceptId>& references() const noexcept { return references_; }
    void add_reference(ConceptId id);

    [[nodiscard]] const Provenance& provenance() const noexcept { return provenance_; }
    [[nodiscard]] std::int64_t createdAtMs() const noexcept { return createdAtMs_; }

    /// Signed contribution: positive for support, negative for refutation.
    [[nodiscard]] double signed_strength() const noexcept;

    [[nodiscard]] const char* polarity_name() const noexcept;
    [[nodiscard]] const char* kind_name() const noexcept;

    [[nodiscard]] std::string to_string() const;

private:
    EvidenceId id_;
    std::string description_;
    Polarity polarity_{Polarity::Neutral};
    Kind kind_{Kind::Observation};
    double strength_{0.5};
    std::vector<ConceptId> references_;
    Provenance provenance_;
    std::int64_t createdAtMs_{0};
};

}  // namespace nexus
