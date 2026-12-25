#pragma once

#include "core/types.hpp"
#include "epistemic/epistemic_state.hpp"
#include "epistemic/knowledge_version.hpp"
#include "epistemic/revision_record.hpp"
#include "infrastructure/ids.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nexus::epistemic {

/// Immutable snapshot of one knowledge object at one version. Snapshots are
/// the ONLY thing the exploratory ledger stores: revisions create new
/// snapshots, they never mutate an existing one.
///
/// The payload is intentionally opaque here (a string blob) because the
/// epistemic layer must not depend on concept_model. Concept-model code
/// serializes its component into `payload`; the epistemic layer only tracks
/// identity, provenance, state and lineage.
struct Snapshot {
    KnowledgeVersion version;
    ConceptId anchor;                    ///< concept id in AtomStore this refers to
    ComponentKind component{ComponentKind::Schema};
    EpistemicState state{EpistemicState::Exploratory};
    NotEvaluableReason not_evaluable{NotEvaluableReason::None};
    Provenance provenance;
    Confidence confidence;
    std::string payload;                 ///< serialized component (owned by callers)
    std::vector<KnowledgeVersion> depends_on;
    std::int64_t createdAtMs{0};

    [[nodiscard]] bool valid() const noexcept { return version.valid(); }
};

/// One entry in a lineage: a snapshot plus the record of how it came to be.
struct LineageEntry {
    Snapshot snapshot;
    RevisionRecord record;
};

/// Immutable, queryable history of one knowledge lineage. Built by the store;
/// callers get a const view.
class SnapshotChain {
public:
    [[nodiscard]] bool empty() const noexcept { return entries_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }

    [[nodiscard]] const Snapshot* at(KnowledgeVersion v) const;
    [[nodiscard]] const Snapshot* latest() const;
    [[nodiscard]] const RevisionRecord* record_at(KnowledgeVersion v) const;

    /// All versions of this lineage, oldest first.
    [[nodiscard]] std::vector<KnowledgeVersion> versions() const;

    /// Versions whose state matches the filter.
    [[nodiscard]] std::vector<KnowledgeVersion> versions_with_state(EpistemicState state) const;

private:
    friend class EpistemicStore;
    std::vector<LineageEntry> entries_;
};

}  // namespace nexus::epistemic
