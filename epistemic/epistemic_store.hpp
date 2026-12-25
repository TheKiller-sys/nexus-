#pragma once

#include "core/types.hpp"
#include "epistemic/epistemic_state.hpp"
#include "epistemic/knowledge_version.hpp"
#include "epistemic/revision_record.hpp"
#include "epistemic/snapshot.hpp"
#include "infrastructure/ids.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nexus::epistemic {

/// Result of a promotion attempt from exploratory to certified. Promotion is
/// PER COMPONENT: a concept can have one component certified and another still
/// exploratory. Partial results are first-class, not an error.
struct PromotionOutcome {
    enum class Status {
        Promoted,      ///< component moved to certified
        Partial,       ///< some sub-claims certified, others left exploratory
        Rejected,      ///< evidence insufficient or refuted
        Pending,       ///< not enough budget to decide
        NotEvaluable,  ///< cannot be evaluated at all
    };

    Status status{Status::Pending};
    ComponentKind component{ComponentKind::Schema};
    KnowledgeVersion source_version;   ///< exploratory version evaluated
    KnowledgeVersion certified_version;  ///< new certified version (if promoted)
    NotEvaluableReason reason{NotEvaluableReason::None};
    std::string detail;
    std::vector<KnowledgeVersion> untouched;  ///< components left exploratory on purpose

    [[nodiscard]] bool promoted() const noexcept {
        return status == Status::Promoted || status == Status::Partial;
    }
};

/// The two ledgers. This is the single entry point for knowledge mutation in
/// the epistemic layer.
///
/// Invariants enforced here:
///  - Certified knowledge is NEVER overwritten. Promotion creates a new
///    lineage entry in the certified ledger; the exploratory one stays.
///  - Exploratory knowledge may read certified knowledge, but certification
///    can never consume exploratory knowledge as fact.
///  - Every mutation appends a RevisionRecord. No silent changes exist.
class EpistemicStore {
public:
    EpistemicStore() = default;

    // --- Creation -----------------------------------------------------------

    /// Registers a new exploratory snapshot and returns its version.
    KnowledgeVersion record_exploratory(ConceptId anchor,
                                        ComponentKind component,
                                        std::string payload,
                                        Provenance provenance,
                                        Confidence confidence,
                                        TraceId trace = {});

    /// Records a revision of an existing lineage. Produces a NEW version; the
    /// previous one stays queryable forever.
    KnowledgeVersion revise(KnowledgeVersion previous,
                            ComponentKind component,
                            std::string payload,
                            EpistemicState new_state,
                            RevisionCause cause,
                            std::string reason,
                            std::vector<ConceptId> evidence = {},
                            TraceId trace = {});

    /// Records a promotion result. On success, the certified ledger gets a new
    /// lineage rooted at the same anchor; the exploratory version is preserved.
    PromotionOutcome promote(KnowledgeVersion exploratory_version,
                             EpistemicState target_state,
                             RevisionCause cause,
                             std::string reason,
                             std::vector<ConceptId> evidence = {},
                             TraceId trace = {});

    /// Marks a version as refuted. Keeps the version; changes its state.
    KnowledgeVersion refute(KnowledgeVersion version,
                            std::string reason,
                            std::vector<ConceptId> evidence = {},
                            TraceId trace = {});

    /// Marks a version as disputed between two provenances. Neither is
    /// preferred; both are recorded.
    KnowledgeVersion dispute(KnowledgeVersion version,
                             KnowledgeVersion competing,
                             std::string reason);

    // --- Queries ------------------------------------------------------------

    [[nodiscard]] const Snapshot* find(KnowledgeVersion v) const;
    [[nodiscard]] const SnapshotChain* chain(KnowledgeLineage lineage) const;

    /// Latest version of a lineage.
    [[nodiscard]] std::optional<KnowledgeVersion> latest(KnowledgeLineage lineage) const;

    /// All lineages anchored to a concept id.
    [[nodiscard]] std::vector<KnowledgeLineage> lineages_for(ConceptId anchor) const;

    /// Latest snapshot of a specific component for a concept, across all
    /// lineages. Prefers certified over exploratory when both exist.
    [[nodiscard]] const Snapshot* latest_for(ConceptId anchor, ComponentKind component) const;

    /// Latest CERTIFIED snapshot of a component. Returns nullptr if none.
    [[nodiscard]] const Snapshot* latest_certified(ConceptId anchor, ComponentKind component) const;

    /// Latest EXPLORATORY snapshot of a component. Returns nullptr if none.
    [[nodiscard]] const Snapshot* latest_exploratory(ConceptId anchor, ComponentKind component) const;

    [[nodiscard]] std::vector<ConceptId> anchors() const;
    [[nodiscard]] std::size_t lineage_count() const noexcept { return chains_.size(); }
    [[nodiscard]] std::size_t version_count() const noexcept { return version_count_; }

    /// Full audit history of a lineage, oldest first.
    [[nodiscard]] std::vector<RevisionRecord> history(KnowledgeLineage lineage) const;

private:
    KnowledgeVersion append(KnowledgeLineage lineage,
                            std::uint32_t revision,
                            ConceptId anchor,
                            ComponentKind component,
                            std::string payload,
                            EpistemicState state,
                            NotEvaluableReason reason,
                            Provenance provenance,
                            Confidence confidence,
                            RevisionCause cause,
                            std::string why,
                            std::vector<ConceptId> evidence,
                            TraceId trace);

    std::map<KnowledgeLineage, SnapshotChain> chains_;
    std::map<ConceptId, std::vector<KnowledgeLineage>> by_anchor_;
    std::size_t version_count_{0};
};

}  // namespace nexus::epistemic
