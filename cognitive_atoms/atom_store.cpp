#include "cognitive_atoms/atom_store.hpp"

#include "infrastructure/error.hpp"
#include "infrastructure/log.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>

namespace nexus {

const char* Contradiction::type_name() const noexcept {
    switch (type) {
        case Type::ConflictingProperty: return "conflicting_property";
        case Type::CyclicIsA: return "cyclic_is_a";
        case Type::ConflictingRelation: return "conflicting_relation";
        case Type::DuplicateConcept: return "duplicate_concept";
        case Type::EvidenceConflict: return "evidence_conflict";
    }
    return "unknown";
}

AtomStore::AtomStore(std::size_t maxConcepts) : maxConcepts_(maxConcepts) {}

// ---------------------------------------------------------------------------
// Concepts
// ---------------------------------------------------------------------------

Concept& AtomStore::add(Concept conceptRef) {
    if (concepts_.size() >= maxConcepts_ && concepts_.find(conceptRef.id().value()) == concepts_.end()) {
        throw NexusError(ErrorCode::ResourceExhausted, "atom_store",
                         "límite de conceptos alcanzado: " + std::to_string(maxConcepts_));
    }
    if (!conceptRef.id().valid()) {
        conceptRef.set_id(ConceptId(nextConceptId_++));
    }
    const std::uint64_t id = conceptRef.id().value();
    if (!conceptRef.canonical().empty()) {
        canonicalIndex_[conceptRef.canonical()] = conceptRef.id();
    }
    auto [it, inserted] = concepts_.insert_or_assign(id, std::move(conceptRef));
    return it->second;
}

Concept* AtomStore::find(ConceptId id) {
    auto it = concepts_.find(id.value());
    return it == concepts_.end() ? nullptr : &it->second;
}

const Concept* AtomStore::find(ConceptId id) const {
    auto it = concepts_.find(id.value());
    return it == concepts_.end() ? nullptr : &it->second;
}

Concept* AtomStore::find_by_canonical(const std::string& canonical) {
    auto it = canonicalIndex_.find(canonical);
    if (it == canonicalIndex_.end()) return nullptr;
    return find(it->second);
}

const Concept* AtomStore::find_by_canonical(const std::string& canonical) const {
    auto it = canonicalIndex_.find(canonical);
    if (it == canonicalIndex_.end()) return nullptr;
    return find(it->second);
}

std::vector<ConceptId> AtomStore::find_by_name(const std::string& name) const {
    const std::string canon = canonicalize(name);
    std::vector<ConceptId> out;
    auto it = canonicalIndex_.find(canon);
    if (it != canonicalIndex_.end()) {
        out.push_back(it->second);
        return out;
    }
    for (const auto& [id, conceptRef] : concepts_) {
        if (conceptRef.canonical().find(canon) != std::string::npos) {
            out.push_back(ConceptId(id));
        }
    }
    return out;
}

bool AtomStore::remove(ConceptId id) {
    auto it = concepts_.find(id.value());
    if (it == concepts_.end()) return false;
    canonicalIndex_.erase(it->second.canonical());
    concepts_.erase(it);

    // Drop dangling relations.
    std::vector<RelationId> toRemove;
    for (const auto& [rid, rel] : relations_) {
        if (rel.from() == id || rel.to() == id) {
            toRemove.push_back(RelationId(rid));
        }
    }
    for (auto rid : toRemove) remove(rid);
    return true;
}

std::pair<ConceptId, bool> AtomStore::add_or_merge(Concept conceptRef, double duplicateThreshold) {
    const std::string canon = conceptRef.canonical().empty() ? canonicalize(conceptRef.name())
                                                         : conceptRef.canonical();
    auto it = canonicalIndex_.find(canon);
    if (it != canonicalIndex_.end()) {
        Concept* existing = find(it->second);
        if (existing) {
            // Merge features and confidence rather than duplicating.
            for (const auto& f : conceptRef.features()) {
                existing->add_feature(f.key, f.weight);
            }
            existing->confidence() = existing->confidence().revised_with(1.0, 0.0);
            return {existing->id(), false};
        }
    }

    // Fuzzy duplicate check against same-kind concepts.
    for (const auto& [id, other] : concepts_) {
        if (other.kind() != conceptRef.kind()) continue;
        if (conceptRef.features().empty() || other.features().empty()) continue;
        if (other.similarity(conceptRef) >= duplicateThreshold) {
            Concept* target = find(ConceptId(id));
            if (target) {
                for (const auto& f : conceptRef.features()) {
                    target->add_feature(f.key, f.weight);
                }
                return {target->id(), false};
            }
        }
    }

    Concept& stored = add(std::move(conceptRef));
    return {stored.id(), true};
}

// ---------------------------------------------------------------------------
// Relations
// ---------------------------------------------------------------------------

Relation& AtomStore::add(Relation relation) {
    if (!relation.id().valid()) {
        relation.set_id(RelationId(nextRelationId_++));
    }
    const std::uint64_t id = relation.id().value();
    outIndex_[relation.from().value()].push_back(relation.id());
    inIndex_[relation.to().value()].push_back(relation.id());
    auto [it, inserted] = relations_.insert_or_assign(id, std::move(relation));
    return it->second;
}

Relation* AtomStore::find(RelationId id) {
    auto it = relations_.find(id.value());
    return it == relations_.end() ? nullptr : &it->second;
}

const Relation* AtomStore::find(RelationId id) const {
    auto it = relations_.find(id.value());
    return it == relations_.end() ? nullptr : &it->second;
}

bool AtomStore::remove(RelationId id) {
    auto it = relations_.find(id.value());
    if (it == relations_.end()) return false;
    auto& outs = outIndex_[it->second.from().value()];
    outs.erase(std::remove(outs.begin(), outs.end(), id), outs.end());
    auto& ins = inIndex_[it->second.to().value()];
    ins.erase(std::remove(ins.begin(), ins.end(), id), ins.end());
    relations_.erase(it);
    return true;
}

std::vector<RelationId> AtomStore::out_edges(ConceptId from,
                                             std::optional<RelationKind> kind) const {
    std::vector<RelationId> out;
    auto it = outIndex_.find(from.value());
    if (it == outIndex_.end()) return out;
    for (auto rid : it->second) {
        auto rel = relations_.find(rid.value());
        if (rel == relations_.end()) continue;
        if (kind && rel->second.kind() != *kind) continue;
        out.push_back(rid);
    }
    return out;
}

std::vector<RelationId> AtomStore::in_edges(ConceptId to,
                                            std::optional<RelationKind> kind) const {
    std::vector<RelationId> out;
    auto it = inIndex_.find(to.value());
    if (it == inIndex_.end()) return out;
    for (auto rid : it->second) {
        auto rel = relations_.find(rid.value());
        if (rel == relations_.end()) continue;
        if (kind && rel->second.kind() != *kind) continue;
        out.push_back(rid);
    }
    return out;
}

std::vector<RelationId> AtomStore::edges_between(ConceptId a, ConceptId b) const {
    std::vector<RelationId> out;
    for (auto rid : out_edges(a)) {
        auto rel = find(rid);
        if (!rel) continue;
        if (rel->to() == b) out.push_back(rid);
    }
    for (auto rid : out_edges(b)) {
        auto rel = find(rid);
        if (!rel) continue;
        if (rel->to() == a && rel->is_symmetric()) out.push_back(rid);
    }
    return out;
}

std::vector<ConceptId> AtomStore::neighbours(ConceptId seed, std::size_t maxDepth,
                                             std::size_t maxResults) const {
    std::vector<ConceptId> result;
    std::unordered_set<std::uint64_t> visited;
    std::deque<std::pair<ConceptId, std::size_t>> queue;
    queue.emplace_back(seed, 0);
    visited.insert(seed.value());

    while (!queue.empty() && result.size() < maxResults) {
        auto [current, depth] = queue.front();
        queue.pop_front();
        if (depth >= maxDepth) continue;

        for (auto rid : out_edges(current)) {
            auto rel = find(rid);
            if (!rel) continue;
            const ConceptId next = rel->to();
            if (visited.insert(next.value()).second) {
                result.push_back(next);
                queue.emplace_back(next, depth + 1);
                if (result.size() >= maxResults) break;
            }
        }
        for (auto rid : in_edges(current)) {
            auto rel = find(rid);
            if (!rel) continue;
            const ConceptId next = rel->from();
            if (visited.insert(next.value()).second) {
                result.push_back(next);
                queue.emplace_back(next, depth + 1);
                if (result.size() >= maxResults) break;
            }
        }
    }
    return result;
}

// ---------------------------------------------------------------------------
// Hypotheses and evidence
// ---------------------------------------------------------------------------

Hypothesis& AtomStore::add(Hypothesis hypothesis) {
    if (!hypothesis.id().valid()) {
        hypothesis.set_id(HypothesisId(nextHypothesisId_++));
    }
    auto [it, inserted] = hypotheses_.insert_or_assign(hypothesis.id().value(), std::move(hypothesis));
    return it->second;
}

Hypothesis* AtomStore::find(HypothesisId id) {
    auto it = hypotheses_.find(id.value());
    return it == hypotheses_.end() ? nullptr : &it->second;
}

const Hypothesis* AtomStore::find(HypothesisId id) const {
    auto it = hypotheses_.find(id.value());
    return it == hypotheses_.end() ? nullptr : &it->second;
}

std::vector<HypothesisId> AtomStore::hypotheses_with_status(Hypothesis::Status status) const {
    std::vector<HypothesisId> out;
    for (const auto& [id, h] : hypotheses_) {
        if (h.status() == status) out.push_back(HypothesisId(id));
    }
    return out;
}

Evidence& AtomStore::add(Evidence evidence) {
    if (!evidence.id().valid()) {
        evidence.set_id(EvidenceId(nextEvidenceId_++));
    }
    auto [it, inserted] = evidence_.insert_or_assign(evidence.id().value(), std::move(evidence));
    return it->second;
}

Evidence* AtomStore::find(EvidenceId id) {
    auto it = evidence_.find(id.value());
    return it == evidence_.end() ? nullptr : &it->second;
}

const Evidence* AtomStore::find(EvidenceId id) const {
    auto it = evidence_.find(id.value());
    return it == evidence_.end() ? nullptr : &it->second;
}

void AtomStore::refresh_hypothesis(HypothesisId id) {
    Hypothesis* h = find(id);
    if (!h) return;
    double positive = 0.0;
    double negative = 0.0;
    for (auto eid : h->evidence()) {
        const Evidence* e = find(eid);
        if (!e) continue;
        const double s = e->signed_strength();
        if (s > 0) positive += s;
        else negative += -s;
    }
    // Hypothesis confidence tracks the evidence ratio, not a Bayesian prior.
    // Laplace smoothing (from_evidence) pulls any single piece of evidence back
    // towards 0.5 — 0.9 support yields 0.655 — which makes the Supported
    // threshold unreachable. Here the ratio is the signal and the mass only
    // modulates how far from the neutral prior we are willing to move.
    const double total = positive + negative;
    if (total <= 0.0) {
        h->confidence() = Confidence::from_evidence(0.0, 0.0);
    } else {
        const double ratio = positive / total;
        // Shrinkage: with little evidence stay near 0.5, with a lot trust the ratio.
        const double shrink = total / (total + 1.0);
        Confidence c;
        c.value = 0.5 + (ratio - 0.5) * shrink;
        c.mass = total;
        h->confidence() = c;
    }
    if (h->confidence().value >= 0.7 && h->status() == Hypothesis::Status::Proposed) {
        h->set_status(Hypothesis::Status::Supported);
    }
    if (negative > positive * 2.0 && h->status() != Hypothesis::Status::Confirmed) {
        h->set_status(Hypothesis::Status::Rejected);
    }
}

// ---------------------------------------------------------------------------
// Integrity
// ---------------------------------------------------------------------------

std::vector<Contradiction> AtomStore::detect_contradictions() const {
    std::vector<Contradiction> out;

    // 1. Cyclic is-a chains.
    for (const auto& [rid, rel] : relations_) {
        if (rel.kind() != RelationKind::IsA) continue;
        const ConceptId a = rel.from();
        const ConceptId b = rel.to();
        for (auto back : edges_between(b, a)) {
            const Relation* r2 = find(back);
            if (r2 && r2->kind() == RelationKind::IsA) {
                Contradiction c;
                c.type = Contradiction::Type::CyclicIsA;
                c.subject = a;
                c.object = b;
                c.relationA = RelationId(rid);
                c.relationB = back;
                c.severity = 0.9;
                const Concept* ca = find(a);
                const Concept* cb = find(b);
                c.description = "ciclo is_a entre " + (ca ? ca->name() : a.str()) + " y " +
                                (cb ? cb->name() : b.str());
                out.push_back(std::move(c));
            }
        }
    }

    // 2. Conflicting property assertions: same subject, same label, opposite
    //    targets where one target is the lexical opposite of the other.
    for (const auto& [rid, rel] : relations_) {
        if (rel.kind() != RelationKind::Property) continue;
        for (const auto& [rid2, rel2] : relations_) {
            if (rid2 <= rid) continue;
            if (rel2.kind() != RelationKind::Property) continue;
            if (rel.from() != rel2.from()) continue;
            if (rel.label() != rel2.label() || rel.label().empty()) continue;
            if (rel.to() == rel2.to()) continue;
            for (auto opp : out_edges(rel.to(), RelationKind::Opposite)) {
                const Relation* o = find(opp);
                if (o && o->to() == rel2.to()) {
                    Contradiction c;
                    c.type = Contradiction::Type::ConflictingProperty;
                    c.subject = rel.from();
                    c.object = rel.to();
                    c.relationA = RelationId(rid);
                    c.relationB = RelationId(rid2);
                    c.severity = 0.8;
                    c.description = "propiedad contradictoria en " +
                                    std::string(find(rel.from()) ? find(rel.from())->name()
                                                                 : rel.from().str());
                    out.push_back(std::move(c));
                }
            }
        }
    }

    // 3. Evidence conflicts: hypotheses with balanced strong evidence.
    for (const auto& [id, h] : hypotheses_) {
        double pos = 0.0;
        double neg = 0.0;
        for (auto eid : h.evidence()) {
            const Evidence* e = find(eid);
            if (!e) continue;
            if (e->signed_strength() > 0) pos += e->strength();
            else neg += e->strength();
        }
        if (pos > 0.3 && neg > 0.3 && std::abs(pos - neg) < 0.15) {
            Contradiction c;
            c.type = Contradiction::Type::EvidenceConflict;
            c.subject = h.subjects().empty() ? ConceptId{} : h.subjects().front();
            c.severity = 0.6;
            c.description = "evidencia equilibrada para hipótesis " + HypothesisId(id).str();
            out.push_back(std::move(c));
        }
    }

    return out;
}

std::vector<Contradiction> AtomStore::detect_duplicates(double threshold) const {
    std::vector<Contradiction> out;
    std::vector<const Concept*> list;
    list.reserve(concepts_.size());
    for (const auto& [id, c] : concepts_) list.push_back(&c);

    for (std::size_t i = 0; i < list.size(); ++i) {
        for (std::size_t j = i + 1; j < list.size(); ++j) {
            if (list[i]->kind() != list[j]->kind()) continue;
            const double sim = list[i]->similarity(*list[j]);
            if (sim >= threshold) {
                Contradiction c;
                c.type = Contradiction::Type::DuplicateConcept;
                c.subject = list[i]->id();
                c.object = list[j]->id();
                c.severity = sim;
                c.description = "posible duplicado: " + list[i]->name() + " ~ " +
                                list[j]->name() + " (sim=" + std::to_string(sim) + ")";
                out.push_back(std::move(c));
            }
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Introspection
// ---------------------------------------------------------------------------

std::vector<ConceptId> AtomStore::all_concepts() const {
    std::vector<ConceptId> out;
    out.reserve(concepts_.size());
    for (const auto& [id, _] : concepts_) out.push_back(ConceptId(id));
    return out;
}

std::vector<RelationId> AtomStore::all_relations() const {
    std::vector<RelationId> out;
    out.reserve(relations_.size());
    for (const auto& [id, _] : relations_) out.push_back(RelationId(id));
    return out;
}

std::vector<HypothesisId> AtomStore::all_hypotheses() const {
    std::vector<HypothesisId> out;
    out.reserve(hypotheses_.size());
    for (const auto& [id, _] : hypotheses_) out.push_back(HypothesisId(id));
    return out;
}

void AtomStore::for_each_concept(const std::function<void(const Concept&)>& fn) const {
    for (const auto& [id, c] : concepts_) fn(c);
}

void AtomStore::clear() {
    concepts_.clear();
    relations_.clear();
    hypotheses_.clear();
    evidence_.clear();
    canonicalIndex_.clear();
    outIndex_.clear();
    inIndex_.clear();
}

}  // namespace nexus
