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
        case Type::MutuallyExclusiveCategories: return "mutually_exclusive_categories";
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
        // The index key must match what add_or_merge uses: a concept with an
        // explicit sense is indexed under "canonical#sense", otherwise under
        // the plain canonical form. Keeping them in sync is what makes
        // find_by_canonical and remove work for both cases.
        const std::string key = conceptRef.has_sense()
                                    ? conceptRef.canonical() + "#" + conceptRef.sense_id()
                                    : conceptRef.canonical();
        canonicalIndex_[key] = conceptRef.id();
    }
    auto [it, inserted] = concepts_.insert_or_assign(id, std::move(conceptRef));
    index_tokens(it->second);
    return it->second;
}

// ---------------------------------------------------------------------------
// Inverted token index
// ---------------------------------------------------------------------------

namespace {

/// Splits a canonical form into tokens. Canonical forms are lowercase and
/// space separated, so a simple split on whitespace and punctuation suffices.
void tokenize_canonical(const std::string& canonical, std::vector<std::string>& out) {
    out.clear();
    std::string current;
    current.reserve(canonical.size());
    for (char c : canonical) {
        const unsigned char uc = static_cast<unsigned char>(c);
        const bool separator = uc == ' ' || uc == '_' || uc == '-' || uc == '.' || uc == ',' ||
                               uc == ';' || uc == ':' || uc == '(' || uc == ')' || uc == '\'' ||
                               uc == '"';
        if (separator) {
            if (!current.empty()) {
                out.push_back(current);
                current.clear();
            }
            continue;
        }
        current.push_back(c);
    }
    if (!current.empty()) out.push_back(current);
}

}  // namespace

void AtomStore::index_tokens(const Concept& conceptRef) {
    std::vector<std::string> tokens;
    tokenize_canonical(conceptRef.canonical(), tokens);
    const std::uint64_t id = conceptRef.id().value();
    for (const auto& t : tokens) {
        auto& bucket = tokenIndex_[t];
        if (std::find(bucket.begin(), bucket.end(), id) == bucket.end()) bucket.push_back(id);
    }
}

void AtomStore::unindex_tokens(const Concept& conceptRef) {
    std::vector<std::string> tokens;
    tokenize_canonical(conceptRef.canonical(), tokens);
    const std::uint64_t id = conceptRef.id().value();
    for (const auto& t : tokens) {
        auto it = tokenIndex_.find(t);
        if (it == tokenIndex_.end()) continue;
        auto& bucket = it->second;
        bucket.erase(std::remove(bucket.begin(), bucket.end(), id), bucket.end());
        if (bucket.empty()) tokenIndex_.erase(it);
    }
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

Concept* AtomStore::find_by_sense(const std::string& canonical, const std::string& sense_id) {
    if (sense_id.empty()) return find_by_canonical(canonical);
    auto it = canonicalIndex_.find(canonical + "#" + sense_id);
    if (it == canonicalIndex_.end()) return nullptr;
    return find(it->second);
}

const Concept* AtomStore::find_by_sense(const std::string& canonical,
                                        const std::string& sense_id) const {
    if (sense_id.empty()) return find_by_canonical(canonical);
    auto it = canonicalIndex_.find(canonical + "#" + sense_id);
    if (it == canonicalIndex_.end()) return nullptr;
    return find(it->second);
}

std::vector<ConceptId> AtomStore::find_by_name(const std::string& name) const {
    const std::string canon = canonicalize(name);
    std::vector<ConceptId> out;
    if (canon.empty()) return out;

    auto it = canonicalIndex_.find(canon);
    if (it != canonicalIndex_.end()) {
        out.push_back(it->second);
        return out;
    }

    // Substring query. Narrow the candidate set with the inverted token index
    // instead of scanning every concept. Each query token is resolved as a
    // prefix range over the ordered token index, so "guard" matches the indexed
    // token "guardian". We intersect the buckets of all query tokens and then
    // verify the full substring on the survivors.
    std::vector<std::string> tokens;
    tokenize_canonical(canon, tokens);
    if (tokens.empty()) return out;

    std::vector<std::uint64_t> candidates;
    bool firstToken = true;

    for (const auto& t : tokens) {
        std::vector<std::uint64_t> bucket;
        // Collect every indexed token that starts with t.
        for (auto it = tokenIndex_.lower_bound(t);
             it != tokenIndex_.end() && it->first.compare(0, t.size(), t) == 0; ++it) {
            bucket.insert(bucket.end(), it->second.begin(), it->second.end());
        }
        if (bucket.empty()) {
            // No indexed token starts with this query token, so no canonical can
            // contain the full query as a substring.
            return out;
        }
        std::sort(bucket.begin(), bucket.end());
        bucket.erase(std::unique(bucket.begin(), bucket.end()), bucket.end());

        if (firstToken) {
            candidates = std::move(bucket);
            firstToken = false;
        } else {
            std::vector<std::uint64_t> intersection;
            std::set_intersection(candidates.begin(), candidates.end(), bucket.begin(), bucket.end(),
                                  std::back_inserter(intersection));
            candidates = std::move(intersection);
            if (candidates.empty()) return out;
        }
    }

    for (std::uint64_t id : candidates) {
        auto cit = concepts_.find(id);
        if (cit == concepts_.end()) continue;
        if (cit->second.canonical().find(canon) != std::string::npos) {
            out.push_back(ConceptId(id));
        }
    }
    return out;
    return out;
}

bool AtomStore::remove(ConceptId id) {
    auto it = concepts_.find(id.value());
    if (it == concepts_.end()) return false;
    // The index key depends on whether the concept carries an explicit sense.
    const std::string key = it->second.has_sense()
                                ? it->second.canonical() + "#" + it->second.sense_id()
                                : it->second.canonical();
    canonicalIndex_.erase(key);
    unindex_tokens(it->second);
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
    // Sense-aware lookup: a concept with a sense_id is a distinct entity from
    // the same canonical form without one. This is what lets "banco#financiero"
    // and "banco#asiento" coexist instead of collapsing into one node.
    const std::string key = conceptRef.has_sense() ? canon + "#" + conceptRef.sense_id() : canon;
    auto it = canonicalIndex_.find(key);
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

    // Fuzzy duplicate check against same-kind concepts. Concepts with an
    // explicit sense are never fuzzy-merged: the caller declared them distinct.
    if (!conceptRef.has_sense()) {
        for (const auto& [id, other] : concepts_) {
            if (other.kind() != conceptRef.kind()) continue;
            if (other.has_sense()) continue;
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
    //
    //    The naive version compared every Property relation against every other
    //    one, which is O(n^2) and dominates health() on a real store. A conflict
    //    is only possible when both relations share BOTH the subject and the
    //    label, so we bucket by that pair first and only compare inside a
    //    bucket. Pairs in different buckets cannot conflict, so this is exact.
    std::unordered_map<std::string, std::vector<std::uint64_t>> propertyBuckets;
    for (const auto& [rid, rel] : relations_) {
        if (rel.kind() != RelationKind::Property) continue;
        if (rel.label().empty()) continue;
        std::string key = std::to_string(rel.from().value());
        key += '\x1f';
        key += rel.label();
        propertyBuckets[std::move(key)].push_back(rid);
    }

    for (const auto& [key, ids] : propertyBuckets) {
        (void)key;
        if (ids.size() < 2) continue;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const Relation* rel = find(RelationId(ids[i]));
            if (!rel) continue;
            for (std::size_t j = i + 1; j < ids.size(); ++j) {
                const Relation* rel2 = find(RelationId(ids[j]));
                if (!rel2) continue;
                if (rel->to() == rel2->to()) continue;
                for (auto opp : out_edges(rel->to(), RelationKind::Opposite)) {
                    const Relation* o = find(opp);
                    if (o && o->to() == rel2->to()) {
                        Contradiction c;
                        c.type = Contradiction::Type::ConflictingProperty;
                        c.subject = rel->from();
                        c.object = rel->to();
                        c.relationA = RelationId(ids[i]);
                        c.relationB = RelationId(ids[j]);
                        c.severity = 0.8;
                        c.description = "propiedad contradictoria en " +
                                        std::string(find(rel->from()) ? find(rel->from())->name()
                                                                     : rel->from().str());
                        out.push_back(std::move(c));
                    }
                }
            }
        }
    }

    // 3. Mutually exclusive categories: the same subject asserted to be an
    //    instance of two categories X and Y where X Opposite Y. This is the
    //    "partition" case: enumerations like "un animal es mamifero, ave o pez"
    //    register Opposite edges between the enumerated siblings, so a later
    //    "perro es animal" + "perro es ave" becomes a formal contradiction.
    //    Bucketed by subject to stay linear in the number of IsA edges.
    std::unordered_map<std::uint64_t, std::vector<std::uint64_t>> isaBySubject;
    for (const auto& [rid, rel] : relations_) {
        if (rel.kind() != RelationKind::IsA) continue;
        isaBySubject[rel.from().value()].push_back(rid);
    }
    for (const auto& [subjVal, ids] : isaBySubject) {
        if (ids.size() < 2) continue;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const Relation* rel = find(RelationId(ids[i]));
            if (!rel) continue;
            for (std::size_t j = i + 1; j < ids.size(); ++j) {
                const Relation* rel2 = find(RelationId(ids[j]));
                if (!rel2) continue;
                if (rel->to() == rel2->to()) continue;
                // Check whether X Opposite Y or Y Opposite X.
                bool exclusive = false;
                for (auto opp : out_edges(rel->to(), RelationKind::Opposite)) {
                    const Relation* o = find(opp);
                    if (o && o->to() == rel2->to()) { exclusive = true; break; }
                }
                if (!exclusive) {
                    for (auto opp : out_edges(rel2->to(), RelationKind::Opposite)) {
                        const Relation* o = find(opp);
                        if (o && o->to() == rel->to()) { exclusive = true; break; }
                    }
                }
                if (!exclusive) continue;
                Contradiction c;
                c.type = Contradiction::Type::MutuallyExclusiveCategories;
                c.subject = ConceptId(subjVal);
                c.object = rel->to();
                c.relationA = RelationId(ids[i]);
                c.relationB = RelationId(ids[j]);
                c.severity = 0.85;
                const Concept* csubj = find(ConceptId(subjVal));
                const Concept* cx = find(rel->to());
                const Concept* cy = find(rel2->to());
                c.description = "categorias mutuamente excluyentes para " +
                                std::string(csubj ? csubj->name() : ConceptId(subjVal).str()) +
                                ": " + (cx ? cx->name() : rel->to().str()) + " y " +
                                (cy ? cy->name() : rel2->to().str());
                out.push_back(std::move(c));
            }
        }
    }

    // 4. Evidence conflicts: hypotheses with balanced strong evidence.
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

    // The naive all-pairs loop is O(n^2) and dominates health() on large stores
    // (1136 concepts => ~645k similarity calls). Two concepts can only be
    // duplicates if they are *related* in one of two ways:
    //   1. They share a token in their canonical form (lexical overlap).
    //   2. They share a feature key (semantic overlap) -- this is the case the
    //      feature vector is designed to catch: "coche" and "automovil" share
    //      no token but both carry {vehiculo, ruedas}.
    // We index both dimensions and only compare pairs that meet either. Pairs
    // with disjoint vocabularies *and* disjoint features cannot be duplicates,
    // so skipping them is exact, not an approximation.
    std::vector<const Concept*> list;
    list.reserve(concepts_.size());
    for (const auto& [id, c] : concepts_) list.push_back(&c);

    // Feature-key index: feature key -> concept ids carrying it.
    std::unordered_map<std::string, std::vector<std::uint64_t>> featureIndex;
    for (const Concept* c : list) {
        for (const auto& f : c->features()) {
            featureIndex[f.key].push_back(c->id().value());
        }
    }

    std::vector<std::string> tokens;
    std::vector<std::uint64_t> candidates;
    for (const Concept* a : list) {
        candidates.clear();

        // 1. Lexical candidates from the inverted token index.
        tokenize_canonical(a->canonical(), tokens);
        for (const auto& t : tokens) {
            const auto it = tokenIndex_.find(t);
            if (it == tokenIndex_.end()) continue;
            for (std::uint64_t cid : it->second) {
                if (cid > a->id().value()) candidates.push_back(cid);
            }
        }

        // 2. Semantic candidates from shared feature keys.
        for (const auto& f : a->features()) {
            const auto it = featureIndex.find(f.key);
            if (it == featureIndex.end()) continue;
            for (std::uint64_t cid : it->second) {
                if (cid > a->id().value()) candidates.push_back(cid);
            }
        }

        if (candidates.empty()) continue;
        std::sort(candidates.begin(), candidates.end());
        candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());

        for (std::uint64_t cid : candidates) {
            const Concept* b = find(ConceptId(cid));
            if (!b) continue;
            if (a->kind() != b->kind()) continue;
            const double sim = a->similarity(*b);
            if (sim >= threshold) {
                Contradiction c;
                c.type = Contradiction::Type::DuplicateConcept;
                c.subject = a->id();
                c.object = b->id();
                c.severity = sim;
                c.description = "posible duplicado: " + a->name() + " ~ " + b->name() +
                                " (sim=" + std::to_string(sim) + ")";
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

// ---------------------------------------------------------------------------
// Rules
// ---------------------------------------------------------------------------

Rule& AtomStore::add(Rule rule) {
    if (!rule.id().valid()) {
        rule.set_id(RuleId(nextRuleId_++));
    }
    const std::uint64_t id = rule.id().value();
    auto [it, inserted] = rules_.insert_or_assign(id, std::move(rule));
    (void)inserted;
    return it->second;
}

Rule* AtomStore::find(RuleId id) {
    const auto it = rules_.find(id.value());
    return it == rules_.end() ? nullptr : &it->second;
}

const Rule* AtomStore::find(RuleId id) const {
    const auto it = rules_.find(id.value());
    return it == rules_.end() ? nullptr : &it->second;
}

std::vector<RuleId> AtomStore::all_rules() const {
    std::vector<RuleId> out;
    out.reserve(rules_.size());
    for (const auto& [id, _] : rules_) out.push_back(RuleId(id));
    return out;
}

Rule* AtomStore::find_rule(const std::vector<ConceptId>& antecedents, ConceptId consequent) {
    for (auto& [id, rule] : rules_) {
        if (rule.consequent() != consequent) continue;
        if (rule.antecedents().size() != antecedents.size()) continue;
        bool same = true;
        for (std::size_t i = 0; i < antecedents.size(); ++i) {
            if (rule.antecedents()[i] != antecedents[i]) {
                same = false;
                break;
            }
        }
        if (same) return &rule;
    }
    return nullptr;
}

void AtomStore::for_each_concept(const std::function<void(const Concept&)>& fn) const {
    for (const auto& [id, c] : concepts_) fn(c);
}

void AtomStore::for_each_relation(const std::function<void(const Relation&)>& fn) const {
    for (const auto& [id, r] : relations_) fn(r);
}

void AtomStore::for_each_rule(const std::function<void(const Rule&)>& fn) const {
    for (const auto& [id, r] : rules_) fn(r);
}

void AtomStore::clear() {
    concepts_.clear();
    relations_.clear();
    hypotheses_.clear();
    evidence_.clear();
    rules_.clear();
    canonicalIndex_.clear();
    outIndex_.clear();
    inIndex_.clear();
    tokenIndex_.clear();
}

}  // namespace nexus
