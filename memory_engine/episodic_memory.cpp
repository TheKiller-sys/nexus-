#include "memory_engine/episodic_memory.hpp"

#include "infrastructure/clock.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace nexus {

double Episode::decayed_activation(double halfLifeHours) const {
    if (halfLifeHours <= 0.0) return activation;
    const double hours = static_cast<double>(now_ms() - timestampMs) / 3600000.0;
    const double factor = std::pow(0.5, hours / halfLifeHours);
    // Reinforcement slows decay: repeated recalls extend effective lifetime.
    const double reinforcement = 1.0 + 0.25 * static_cast<double>(recalls);
    return std::clamp(activation * factor * reinforcement, 0.0, 1.0);
}

EpisodicMemory::EpisodicMemory(std::size_t capacity) : capacity_(capacity) {}

EpisodeId EpisodicMemory::record(std::string summary, std::vector<ConceptId> concepts,
                                 TraceId trace, double salience) {
    Episode e;
    e.id = EpisodeId(nextId_++);
    e.summary = std::move(summary);
    e.concepts = std::move(concepts);
    e.trace = trace;
    e.timestampMs = now_ms();
    e.salience = std::clamp(salience, 0.0, 1.0);
    e.activation = e.salience;

    const EpisodeId id = e.id;
    episodes_.push_back(std::move(e));
    while (episodes_.size() > capacity_) {
        episodes_.pop_front();
    }
    return id;
}

const Episode* EpisodicMemory::get(EpisodeId id) const {
    for (const auto& e : episodes_) {
        if (e.id == id) return &e;
    }
    return nullptr;
}

std::vector<const Episode*> EpisodicMemory::recall(const std::vector<ConceptId>& query,
                                                   std::size_t limit) {
    std::unordered_set<std::uint64_t> q;
    q.reserve(query.size());
    for (auto id : query) q.insert(id.value());

    std::vector<std::pair<double, std::size_t>> scored;
    for (std::size_t i = 0; i < episodes_.size(); ++i) {
        if (episodes_[i].concepts.empty()) continue;
        std::size_t hits = 0;
        for (auto c : episodes_[i].concepts) {
            if (q.count(c.value())) ++hits;
        }
        if (hits == 0) continue;
        const double overlap = static_cast<double>(hits) /
                               static_cast<double>(episodes_[i].concepts.size());
        scored.emplace_back(overlap * episodes_[i].activation, i);
    }

    std::sort(scored.begin(), scored.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });

    std::vector<const Episode*> out;
    for (std::size_t i = 0; i < scored.size() && out.size() < limit; ++i) {
        auto& ep = episodes_[scored[i].second];
        ep.activation = std::min(1.0, ep.activation + 0.1);
        ++ep.recalls;
        out.push_back(&ep);
    }
    return out;
}

std::vector<const Episode*> EpisodicMemory::recent(std::size_t limit) const {
    std::vector<const Episode*> out;
    for (auto it = episodes_.rbegin(); it != episodes_.rend() && out.size() < limit; ++it) {
        out.push_back(&*it);
    }
    return out;
}

std::size_t EpisodicMemory::decay(double halfLifeHours, double forgetThreshold) {
    std::size_t forgotten = 0;
    std::deque<Episode> kept;
    for (auto& e : episodes_) {
        e.activation = e.decayed_activation(halfLifeHours);
        if (e.activation < forgetThreshold) {
            ++forgotten;
            continue;
        }
        kept.push_back(std::move(e));
    }
    episodes_ = std::move(kept);
    return forgotten;
}

void EpisodicMemory::clear() {
    episodes_.clear();
}

void EpisodicMemory::restore(Episode ep) {
    // Keep nextId_ ahead of anything restored so new episodes never collide
    // with a reloaded one.
    const std::uint64_t restoredId = ep.id.value();
    if (restoredId >= nextId_) nextId_ = restoredId + 1;
    episodes_.push_back(std::move(ep));
    while (episodes_.size() > capacity_) episodes_.pop_front();
}

}  // namespace nexus
