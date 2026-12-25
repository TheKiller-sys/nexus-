#include "epistemic/snapshot.hpp"

namespace nexus::epistemic {

const Snapshot* SnapshotChain::at(KnowledgeVersion v) const {
    for (const auto& e : entries_) {
        if (e.snapshot.version == v) return &e.snapshot;
    }
    return nullptr;
}

const Snapshot* SnapshotChain::latest() const {
    if (entries_.empty()) return nullptr;
    return &entries_.back().snapshot;
}

const RevisionRecord* SnapshotChain::record_at(KnowledgeVersion v) const {
    for (const auto& e : entries_) {
        if (e.snapshot.version == v) return &e.record;
    }
    return nullptr;
}

std::vector<KnowledgeVersion> SnapshotChain::versions() const {
    std::vector<KnowledgeVersion> out;
    out.reserve(entries_.size());
    for (const auto& e : entries_) out.push_back(e.snapshot.version);
    return out;
}

std::vector<KnowledgeVersion> SnapshotChain::versions_with_state(EpistemicState state) const {
    std::vector<KnowledgeVersion> out;
    for (const auto& e : entries_) {
        if (e.snapshot.state == state) out.push_back(e.snapshot.version);
    }
    return out;
}

}  // namespace nexus::epistemic
