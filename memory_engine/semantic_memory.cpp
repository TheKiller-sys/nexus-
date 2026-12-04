#include "memory_engine/semantic_memory.hpp"

#include "infrastructure/clock.hpp"
#include "infrastructure/log.hpp"

#include <algorithm>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace nexus {

SemanticMemory::SemanticMemory(AtomStore& store) : store_(store) {}

std::optional<ConceptId> SemanticMemory::lookup(const std::string& surface) const {
    const std::string canon = canonicalize(surface);
    if (const Concept* c = store_.find_by_canonical(canon)) {
        return c->id();
    }
    return std::nullopt;
}

std::vector<SemanticHit> SemanticMemory::spread_activation(
    const std::vector<ConceptId>& seeds, std::size_t maxDepth, std::size_t limit) const {
    std::unordered_map<std::uint64_t, double> scores;
    std::unordered_map<std::uint64_t, std::size_t> depths;
    std::unordered_map<std::uint64_t, std::string> via;

    std::queue<std::tuple<ConceptId, std::size_t, double>> queue;
    for (auto s : seeds) {
        if (!s.valid()) continue;
        scores[s.value()] = 1.0;
        depths[s.value()] = 0;
        via[s.value()] = "seed";
        queue.emplace(s, 0, 1.0);
    }

    while (!queue.empty()) {
        auto [current, depth, energy] = queue.front();
        queue.pop();
        if (depth >= maxDepth) continue;

        auto expand = [&](ConceptId next, const Relation& rel, const char* direction) {
            const double edgeWeight = rel.weight() * rel.confidence().value;
            const double propagated = energy * 0.6 * edgeWeight;
            if (propagated < 0.05) return;
            auto it = scores.find(next.value());
            if (it != scores.end() && it->second >= propagated) return;
            scores[next.value()] = propagated;
            depths[next.value()] = depth + 1;
            via[next.value()] = std::string(direction) + ":" + nexus::to_string(rel.kind());
            queue.emplace(next, depth + 1, propagated);
        };

        for (auto rid : store_.out_edges(current)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            expand(r->to(), *r, "out");
        }
        for (auto rid : store_.in_edges(current)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            expand(r->from(), *r, "in");
        }
    }

    std::vector<SemanticHit> hits;
    hits.reserve(scores.size());
    for (const auto& [id, score] : scores) {
        if (score >= 1.0) continue;  // skip seeds themselves
        SemanticHit h;
        h.conceptId = ConceptId(id);
        h.score = score;
        h.depth = depths[id];
        h.via = via[id];
        hits.push_back(std::move(h));
    }

    std::sort(hits.begin(), hits.end(),
              [](const SemanticHit& a, const SemanticHit& b) { return a.score > b.score; });
    if (hits.size() > limit) hits.resize(limit);
    return hits;
}

std::vector<SemanticHit> SemanticMemory::similar_to(ConceptId seed, std::size_t limit,
                                                    double minScore) const {
    std::vector<SemanticHit> hits;
    const Concept* base = store_.find(seed);
    if (!base) return hits;

    store_.for_each_concept([&](const Concept& c) {
        if (c.id() == seed) return;
        double sim = c.similarity(*base);
        // Boost same-kind matches slightly: a property is more likely to be
        // similar to another property than to an entity.
        if (c.kind() == base->kind()) sim = std::min(1.0, sim * 1.1);
        if (sim < minScore) return;
        SemanticHit h;
        h.conceptId = c.id();
        h.score = sim;
        h.depth = 1;
        h.via = "feature_similarity";
        hits.push_back(std::move(h));
    });

    std::sort(hits.begin(), hits.end(),
              [](const SemanticHit& a, const SemanticHit& b) { return a.score > b.score; });
    if (hits.size() > limit) hits.resize(limit);
    return hits;
}

std::size_t SemanticMemory::consolidate(double threshold) {
    const auto duplicates = store_.detect_duplicates(threshold);
    std::size_t merges = 0;

    for (const auto& d : duplicates) {
        const Concept* a = store_.find(d.subject);
        const Concept* b = store_.find(d.object);
        if (!a || !b) continue;

        // Survivor: higher confidence, then older.
        ConceptId survivor = a->confidence().value >= b->confidence().value ? a->id() : b->id();
        ConceptId victim = survivor == a->id() ? b->id() : a->id();

        Concept* s = store_.find(survivor);
        const Concept* v = store_.find(victim);
        if (!s || !v) continue;

        for (const auto& f : v->features()) {
            s->add_feature(f.key, f.weight);
        }
        s->confidence() = s->confidence().revised_with(1.0, 0.2);

        // Rewire relations pointing at the victim.
        for (auto rid : store_.all_relations()) {
            Relation* r = store_.find(rid);
            if (!r) continue;
            bool changed = false;
            if (r->to() == victim) {
                Relation rewired = Relation::create(r->from(), survivor, r->kind(), r->provenance());
                rewired.set_label(r->label());
                rewired.confidence() = r->confidence();
                store_.remove(rid);
                store_.add(std::move(rewired));
                changed = true;
            }
            if (!changed && r->from() == victim) {
                Relation rewired = Relation::create(survivor, r->to(), r->kind(), r->provenance());
                rewired.set_label(r->label());
                rewired.confidence() = r->confidence();
                store_.remove(rid);
                store_.add(std::move(rewired));
            }
        }

        store_.remove(victim);
        ++merges;
        log_debug("semantic_memory", "consolidados " + a->name() + " y " + b->name());
    }
    return merges;
}

std::vector<ConceptId> SemanticMemory::stale(std::int64_t olderThanMs,
                                             double maxConfidence) const {
    const std::int64_t cutoff = now_ms() - olderThanMs;
    std::vector<ConceptId> out;
    store_.for_each_concept([&](const Concept& c) {
        if (c.updatedAtMs() < cutoff && c.confidence().value <= maxConfidence) {
            out.push_back(c.id());
        }
    });
    return out;
}

}  // namespace nexus
