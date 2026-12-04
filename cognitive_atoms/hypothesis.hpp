#pragma once

#include "cognitive_atoms/concept.hpp"
#include "cognitive_atoms/relation.hpp"
#include "core/types.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// A hypothesis is a proposition the system entertains but has not committed
/// to. It is the currency exchanged between the discovery engine (which
/// proposes) and the analytical core (which verifies).
class Hypothesis {
public:
    enum class Status {
        Proposed,
        UnderReview,
        Supported,
        Rejected,
        Confirmed,
        Superseded,
    };

    Hypothesis() = default;

    static Hypothesis create(std::string statement, Provenance provenance);

    [[nodiscard]] HypothesisId id() const noexcept { return id_; }
    void set_id(HypothesisId id) noexcept { id_ = id; }

    [[nodiscard]] const std::string& statement() const noexcept { return statement_; }
    void set_statement(std::string s) { statement_ = std::move(s); }

    [[nodiscard]] Status status() const noexcept { return status_; }
    void set_status(Status s) noexcept { status_ = s; }
    [[nodiscard]] const char* status_name() const noexcept;

    [[nodiscard]] const Confidence& confidence() const noexcept { return confidence_; }
    Confidence& confidence() noexcept { return confidence_; }

    [[nodiscard]] double novelty() const noexcept { return novelty_; }
    void set_novelty(double n) noexcept { novelty_ = n; }

    [[nodiscard]] const std::vector<ConceptId>& subjects() const noexcept { return subjects_; }
    void add_subject(ConceptId id);

    [[nodiscard]] const std::vector<ConceptId>& objects() const noexcept { return objects_; }
    void add_object(ConceptId id);

    [[nodiscard]] const std::vector<EvidenceId>& evidence() const noexcept { return evidence_; }
    void add_evidence(EvidenceId id);

    [[nodiscard]] const std::vector<HypothesisId>& alternatives() const noexcept {
        return alternatives_;
    }
    void add_alternative(HypothesisId id);

    [[nodiscard]] const Provenance& provenance() const noexcept { return provenance_; }
    void set_provenance(Provenance p) { provenance_ = std::move(p); }

    [[nodiscard]] std::int64_t createdAtMs() const noexcept { return createdAtMs_; }

    /// Ranking score used by the decision engine: confidence weighted by
    /// novelty and supporting evidence mass.
    [[nodiscard]] double score() const noexcept;

    [[nodiscard]] std::string to_string() const;

private:
    HypothesisId id_;
    std::string statement_;
    Status status_{Status::Proposed};
    Confidence confidence_;
    double novelty_{0.0};
    std::vector<ConceptId> subjects_;
    std::vector<ConceptId> objects_;
    std::vector<EvidenceId> evidence_;
    std::vector<HypothesisId> alternatives_;
    Provenance provenance_;
    std::int64_t createdAtMs_{0};
};

}  // namespace nexus
