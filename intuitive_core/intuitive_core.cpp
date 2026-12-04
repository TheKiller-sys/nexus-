#include "intuitive_core/intuitive_core.hpp"

#include <algorithm>
#include <unordered_set>

namespace nexus {

const char* Intuition::kind_name() const noexcept {
    switch (kind) {
        case Kind::Association: return "association";
        case Kind::Recognition: return "recognition";
        case Kind::Analogy: return "analogy";
        case Kind::Possibility: return "possibility";
    }
    return "unknown";
}

IntuitiveCore::IntuitiveCore(AtomStore& store, AssociativeMemory& associative,
                             SemanticMemory& semantic, Config config)
    : store_(store),
      associative_(associative),
      semantic_(semantic),
      config_(std::move(config)) {}

std::vector<Intuition> IntuitiveCore::recognize(const std::vector<ConceptId>& input,
                                                std::size_t limit) const {
    std::vector<Intuition> out;
    std::unordered_set<std::uint64_t> seen;
    for (auto id : input) seen.insert(id.value());

    for (auto id : input) {
        // Fast screen with key overlap, then refine with cosine.
        for (const auto& hit : semantic_.similar_to(id, limit * 2, 0.25)) {
            if (seen.count(hit.conceptId.value())) continue;
            const Concept* c = store_.find(hit.conceptId);
            if (!c) continue;
            Intuition intuition;
            intuition.kind = Intuition::Kind::Recognition;
            intuition.concepts = {id, hit.conceptId};
            intuition.strength = hit.score;
            // Intuitive confidence is intentionally capped: it is a hunch.
            intuition.confidence = std::min(0.6, hit.score * 0.7);
            intuition.hint = "se parece a lo que ya conozco: " + c->name();
            out.push_back(std::move(intuition));
        }
    }

    std::sort(out.begin(), out.end(),
              [](const Intuition& a, const Intuition& b) { return a.strength > b.strength; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

std::vector<Intuition> IntuitiveCore::associate(const std::vector<ConceptId>& input,
                                                std::size_t limit) const {
    std::vector<Intuition> out;
    std::unordered_set<std::uint64_t> seen;
    for (auto id : input) seen.insert(id.value());

    for (auto id : input) {
        for (const auto& [other, weight] : associative_.associates(id, limit)) {
            if (seen.count(other.value())) continue;
            const Concept* c = store_.find(other);
            if (!c) continue;
            Intuition intuition;
            intuition.kind = Intuition::Kind::Association;
            intuition.concepts = {id, other};
            intuition.strength = weight;
            intuition.confidence = std::min(0.5, weight * 0.6);
            intuition.hint = "asociado con " + c->name();
            out.push_back(std::move(intuition));
        }
    }

    std::sort(out.begin(), out.end(),
              [](const Intuition& a, const Intuition& b) { return a.strength > b.strength; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

std::vector<Intuition> IntuitiveCore::transfer(const std::vector<ConceptId>& input,
                                               std::size_t limit) const {
    std::vector<Intuition> out;
    for (auto id : input) {
        const Concept* base = store_.find(id);
        if (!base) continue;

        // Find a structurally similar concept in a different neighbourhood.
        const auto neighbours = store_.neighbours(id, 1, 16);
        std::unordered_set<std::uint64_t> near;
        for (auto n : neighbours) near.insert(n.value());

        const Concept* best = nullptr;
        double bestSim = 0.0;
        store_.for_each_concept([&](const Concept& c) {
            if (c.id() == id) return;
            if (near.count(c.id().value())) return;
            if (c.kind() != base->kind()) return;
            const double sim = c.similarity(*base);
            if (sim > bestSim) {
                bestSim = sim;
                best = &c;
            }
        });

        if (best && bestSim >= 0.4) {
            Intuition intuition;
            intuition.kind = Intuition::Kind::Analogy;
            intuition.concepts = {id, best->id()};
            intuition.strength = bestSim;
            intuition.confidence = std::min(0.55, bestSim * 0.65);
            intuition.hint = "lo que sé de " + best->name() + " podría aplicarse a " +
                             base->name();
            out.push_back(std::move(intuition));
        }
    }

    std::sort(out.begin(), out.end(),
              [](const Intuition& a, const Intuition& b) { return a.strength > b.strength; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

std::vector<Intuition> IntuitiveCore::generate_possibilities(const std::vector<ConceptId>& input,
                                                             std::size_t limit) const {
    std::vector<Intuition> out;
    std::unordered_set<std::uint64_t> seen;
    for (auto id : input) seen.insert(id.value());

    // Anything reachable in two hops is a candidate possibility.
    for (auto id : input) {
        for (auto mid : store_.neighbours(id, 1, 12)) {
            for (auto far : store_.neighbours(mid, 1, 12)) {
                if (seen.count(far.value())) continue;
                if (far == id) continue;
                const Concept* c = store_.find(far);
                if (!c) continue;

                Intuition intuition;
                intuition.kind = Intuition::Kind::Possibility;
                intuition.concepts = {id, far};
                // Distance discounts strength: two hops is weaker than one.
                intuition.strength = 0.4;
                intuition.confidence = 0.25;
                intuition.hint = "podría estar relacionado: " + c->name();
                out.push_back(std::move(intuition));
                if (out.size() >= limit * 2) break;
            }
            if (out.size() >= limit * 2) break;
        }
    }

    // Deduplicate by target concept.
    std::vector<Intuition> unique;
    std::unordered_set<std::uint64_t> targets;
    for (auto& i : out) {
        if (i.concepts.size() < 2) continue;
        if (!targets.insert(i.concepts[1].value()).second) continue;
        unique.push_back(std::move(i));
        if (unique.size() >= limit) break;
    }
    return unique;
}

std::vector<Intuition> IntuitiveCore::think(const std::vector<ConceptId>& input,
                                            std::size_t limit) const {
    std::vector<Intuition> out;

    auto merge = [&](std::vector<Intuition> batch) {
        for (auto& i : batch) out.push_back(std::move(i));
    };

    merge(recognize(input, limit / 2 + 1));
    merge(associate(input, limit / 2 + 1));
    merge(transfer(input, limit / 3 + 1));
    merge(generate_possibilities(input, limit / 3 + 1));

    // Boost intuitions that appear through multiple channels: convergence is
    // itself evidence, even pre-analytically.
    for (std::size_t i = 0; i < out.size(); ++i) {
        for (std::size_t j = i + 1; j < out.size(); ++j) {
            if (out[i].concepts.size() < 2 || out[j].concepts.size() < 2) continue;
            if (out[i].concepts[1] == out[j].concepts[1] &&
                out[i].kind != out[j].kind) {
                out[i].strength = std::min(1.0, out[i].strength * 1.2);
                out[j].strength = std::min(1.0, out[j].strength * 1.2);
            }
        }
    }

    std::sort(out.begin(), out.end(),
              [](const Intuition& a, const Intuition& b) { return a.strength > b.strength; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

}  // namespace nexus
