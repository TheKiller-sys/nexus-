#include "epistemic/epistemic_store.hpp"

#include "infrastructure/clock.hpp"

#include <algorithm>

namespace nexus::epistemic {

namespace {

std::int64_t now_ms() {
    return nexus::now_ms();
}

}  // namespace

KnowledgeVersion EpistemicStore::append(KnowledgeLineage lineage,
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
                                         TraceId trace) {
    Snapshot snap;
    snap.version = KnowledgeVersion{lineage, revision};
    snap.anchor = anchor;
    snap.component = component;
    snap.state = state;
    snap.not_evaluable = reason;
    snap.provenance = std::move(provenance);
    snap.confidence = confidence;
    snap.payload = std::move(payload);
    snap.createdAtMs = now_ms();

    RevisionRecord rec;
    rec.version = snap.version;
    rec.cause = cause;
    rec.reason = std::move(why);
    rec.trace = trace;
    rec.evidence = std::move(evidence);
    rec.changed_components.push_back(component);
    rec.timestampMs = snap.createdAtMs;

    auto& chain = chains_[lineage];
    if (!chain.entries_.empty()) {
        rec.previous = chain.entries_.back().snapshot.version;
    }
    chain.entries_.push_back(LineageEntry{std::move(snap), std::move(rec)});

    ++version_count_;
    return KnowledgeVersion{lineage, revision};
}

KnowledgeVersion EpistemicStore::record_exploratory(ConceptId anchor,
                                                    ComponentKind component,
                                                    std::string payload,
                                                    Provenance provenance,
                                                    Confidence confidence,
                                                    TraceId trace) {
    KnowledgeLineage lineage = new_lineage();
    by_anchor_[anchor].push_back(lineage);
    return append(lineage,
                  0,
                  anchor,
                  component,
                  std::move(payload),
                  EpistemicState::Exploratory,
                  NotEvaluableReason::None,
                  std::move(provenance),
                  confidence,
                  RevisionCause::Creation,
                  "exploratory snapshot created",
                  {},
                  trace);
}

KnowledgeVersion EpistemicStore::revise(KnowledgeVersion previous,
                                        ComponentKind component,
                                        std::string payload,
                                        EpistemicState new_state,
                                        RevisionCause cause,
                                        std::string reason,
                                        std::vector<ConceptId> evidence,
                                        TraceId trace) {
    auto it = chains_.find(previous.lineage);
    if (it == chains_.end()) {
        // Unknown lineage: cannot revise what does not exist. Return invalid.
        return {};
    }
    const Snapshot* prev_snap = it->second.at(previous);
    if (prev_snap == nullptr) {
        return {};
    }

    // Certified knowledge is immutable. Revising a certified version requires
    // an explicit new lineage (promotion path) or a demotion cause.
    if (prev_snap->state == EpistemicState::Certified &&
        cause != RevisionCause::Demotion &&
        cause != RevisionCause::DependencyInvalidation &&
        cause != RevisionCause::Refutation) {
        return {};
    }

    Provenance prov = prev_snap->provenance;
    Confidence conf = prev_snap->confidence;
    ConceptId anchor = prev_snap->anchor;
    std::uint32_t next_rev = previous.revision + 1;

    KnowledgeVersion created = append(previous.lineage,
                                      next_rev,
                                      anchor,
                                      component,
                                      std::move(payload),
                                      new_state,
                                      NotEvaluableReason::None,
                                      std::move(prov),
                                      conf,
                                      cause,
                                      std::move(reason),
                                      std::move(evidence),
                                      trace);

    // Record causal link so the audit trail knows what this revision replaced.
    auto& chain = chains_[previous.lineage];
    if (!chain.entries_.empty()) {
        chain.entries_.back().record.previous = previous;
    }
    return created;
}

PromotionOutcome EpistemicStore::promote(KnowledgeVersion exploratory_version,
                                         EpistemicState target_state,
                                         RevisionCause cause,
                                         std::string reason,
                                         std::vector<ConceptId> evidence,
                                         TraceId trace) {
    PromotionOutcome out;
    out.source_version = exploratory_version;

    const Snapshot* src = find(exploratory_version);
    if (src == nullptr) {
        out.status = PromotionOutcome::Status::Rejected;
        out.detail = "source version not found";
        return out;
    }
    out.component = src->component;

    if (!is_exploratory(src->state)) {
        out.status = PromotionOutcome::Status::Rejected;
        out.detail = "source is not exploratory";
        return out;
    }
    if (target_state != EpistemicState::Certified && target_state != EpistemicState::Supported) {
        out.status = PromotionOutcome::Status::Rejected;
        out.detail = "invalid promotion target";
        return out;
    }

    // New lineage in the certified ledger. The exploratory version stays.
    KnowledgeLineage lineage = new_lineage();
    by_anchor_[src->anchor].push_back(lineage);

    KnowledgeVersion certified = append(lineage,
                                        0,
                                        src->anchor,
                                        src->component,
                                        src->payload,
                                        target_state,
                                        NotEvaluableReason::None,
                                        src->provenance,
                                        src->confidence,
                                        cause,
                                        std::move(reason),
                                        std::move(evidence),
                                        trace);

    out.status = PromotionOutcome::Status::Promoted;
    out.certified_version = certified;
    return out;
}

KnowledgeVersion EpistemicStore::refute(KnowledgeVersion version,
                                        std::string reason,
                                        std::vector<ConceptId> evidence,
                                        TraceId trace) {
    const Snapshot* src = find(version);
    if (src == nullptr) return {};
    return revise(version,
                  src->component,
                  src->payload,
                  EpistemicState::Refuted,
                  RevisionCause::Refutation,
                  std::move(reason),
                  std::move(evidence),
                  trace);
}

KnowledgeVersion EpistemicStore::dispute(KnowledgeVersion version,
                                         KnowledgeVersion competing,
                                         std::string reason) {
    const Snapshot* src = find(version);
    const Snapshot* other = find(competing);
    if (src == nullptr || other == nullptr) return {};

    KnowledgeVersion created = revise(version,
                                      src->component,
                                      src->payload,
                                      EpistemicState::Disputed,
                                      RevisionCause::DependencyInvalidation,
                                      std::move(reason),
                                      {},
                                      {});
    if (!created.valid()) return {};

    auto& chain = chains_[version.lineage];
    if (!chain.entries_.empty()) {
        chain.entries_.back().record.invalidated_versions.push_back(competing);
    }
    return created;
}

const Snapshot* EpistemicStore::find(KnowledgeVersion v) const {
    auto it = chains_.find(v.lineage);
    if (it == chains_.end()) return nullptr;
    return it->second.at(v);
}

const SnapshotChain* EpistemicStore::chain(KnowledgeLineage lineage) const {
    auto it = chains_.find(lineage);
    if (it == chains_.end()) return nullptr;
    return &it->second;
}

std::optional<KnowledgeVersion> EpistemicStore::latest(KnowledgeLineage lineage) const {
    auto it = chains_.find(lineage);
    if (it == chains_.end()) return std::nullopt;
    const Snapshot* s = it->second.latest();
    if (s == nullptr) return std::nullopt;
    return s->version;
}

std::vector<KnowledgeLineage> EpistemicStore::lineages_for(ConceptId anchor) const {
    auto it = by_anchor_.find(anchor);
    if (it == by_anchor_.end()) return {};
    return it->second;
}

const Snapshot* EpistemicStore::latest_for(ConceptId anchor, ComponentKind component) const {
    const Snapshot* certified = latest_certified(anchor, component);
    if (certified != nullptr) return certified;
    return latest_exploratory(anchor, component);
}

const Snapshot* EpistemicStore::latest_certified(ConceptId anchor, ComponentKind component) const {
    const Snapshot* best = nullptr;
    auto it = by_anchor_.find(anchor);
    if (it == by_anchor_.end()) return nullptr;
    for (KnowledgeLineage lineage : it->second) {
        const SnapshotChain* c = chain(lineage);
        if (c == nullptr) continue;
        const Snapshot* s = c->latest();
        if (s == nullptr) continue;
        if (s->component != component) continue;
        if (s->state != EpistemicState::Certified) continue;
        if (best == nullptr || s->createdAtMs >= best->createdAtMs) best = s;
    }
    return best;
}

const Snapshot* EpistemicStore::latest_exploratory(ConceptId anchor, ComponentKind component) const {
    const Snapshot* best = nullptr;
    auto it = by_anchor_.find(anchor);
    if (it == by_anchor_.end()) return nullptr;
    for (KnowledgeLineage lineage : it->second) {
        const SnapshotChain* c = chain(lineage);
        if (c == nullptr) continue;
        const Snapshot* s = c->latest();
        if (s == nullptr) continue;
        if (s->component != component) continue;
        if (!is_exploratory(s->state)) continue;
        if (best == nullptr || s->createdAtMs >= best->createdAtMs) best = s;
    }
    return best;
}

std::vector<ConceptId> EpistemicStore::anchors() const {
    std::vector<ConceptId> out;
    out.reserve(by_anchor_.size());
    for (const auto& [id, _] : by_anchor_) out.push_back(id);
    return out;
}

std::vector<RevisionRecord> EpistemicStore::history(KnowledgeLineage lineage) const {
    std::vector<RevisionRecord> out;
    auto it = chains_.find(lineage);
    if (it == chains_.end()) return out;
    out.reserve(it->second.entries_.size());
    for (const auto& e : it->second.entries_) out.push_back(e.record);
    return out;
}

}  // namespace nexus::epistemic
