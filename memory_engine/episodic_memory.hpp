#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "core/types.hpp"

#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// One remembered experience: what happened, when, with what activation.
struct Episode {
    EpisodeId id;
    std::string summary;
    std::vector<ConceptId> concepts;
    TraceId trace;
    std::int64_t timestampMs{0};
    double salience{0.5};   ///< importance at encoding time
    double activation{0.5}; ///< current retrieval strength
    std::uint32_t recalls{0};

    [[nodiscard]] double decayed_activation(double halfLifeHours) const;
};

/// Episodic memory: ordered record of experiences with decay and reinforcement.
class EpisodicMemory {
public:
    explicit EpisodicMemory(std::size_t capacity = 10000);

    EpisodeId record(std::string summary, std::vector<ConceptId> concepts, TraceId trace,
                     double salience = 0.5);

    [[nodiscard]] const Episode* get(EpisodeId id) const;

    /// Retrieves episodes whose concepts overlap the query, ranked by
    /// activation * overlap. Reinforcement increases activation.
    [[nodiscard]] std::vector<const Episode*> recall(const std::vector<ConceptId>& query,
                                                     std::size_t limit = 8);

    /// Retrieves the most recent episodes regardless of content.
    [[nodiscard]] std::vector<const Episode*> recent(std::size_t limit = 8) const;

    /// Applies exponential decay to every episode. Returns how many dropped
    /// below the forgetting threshold.
    std::size_t decay(double halfLifeHours, double forgetThreshold);

    [[nodiscard]] std::size_t size() const noexcept { return episodes_.size(); }
    void clear();

    /// Restores an episode verbatim, preserving its id, timestamp, salience,
    /// activation and recall count. Used by persistence so a reloaded episode
    /// is the same episode, not a fresh one with the same text.
    void restore(Episode ep);

private:
    std::size_t capacity_;
    std::deque<Episode> episodes_;
    std::uint64_t nextId_{1};
};

}  // namespace nexus
