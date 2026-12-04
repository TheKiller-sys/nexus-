#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "core/types.hpp"
#include "infrastructure/config.hpp"
#include "memory_engine/memory_engine.hpp"
#include "reasoning_engine/deductive.hpp"

#include <string>
#include <vector>

namespace nexus {

/// One recorded evolutionary change: what the system believed before and after.
struct EvolutionRecord {
    std::uint64_t id{0};
    std::string description;
    std::vector<ConceptId> affected;
    double confidenceBefore{0.0};
    double confidenceAfter{0.0};
    std::int64_t timestampMs{0};
    std::string kind;  ///< "acquire", "revise", "consolidate", "prune", "adapt"
};

/// A learned strategy preference: which reasoning mode works for which problem
/// shape.
struct StrategyPreference {
    std::string problemShape;
    Inference::Mode mode{Inference::Mode::Deductive};
    std::uint32_t uses{0};
    std::uint32_t successes{0};

    [[nodiscard]] double success_rate() const noexcept;
};

/// Cognitive evolution: the learning loop. It acquires knowledge from
/// experiences, revises beliefs that turned out wrong, consolidates memory and
/// guards against degradation.
class CognitiveEvolution {
public:
    CognitiveEvolution(AtomStore& store, MemoryEngine& memory, Config config = default_config());

    /// Acquires knowledge from a successful cognitive cycle.
    void acquire(const std::vector<ConceptId>& concepts, double confidence,
                 const std::string& source);

    /// Revises a belief after its prediction failed.
    void revise(ConceptId conceptRef, bool predictionWasCorrect, double observedConfidence);

    /// Consolidates memory and records the change.
    void consolidate();

    /// Detects degradation: confidence collapsing or contradictions growing.
    [[nodiscard]] bool degrading() const;

    /// Adapts strategy: records which reasoning mode worked for a problem shape.
    void record_strategy(const std::string& problemShape, Inference::Mode mode, bool success);

    /// Returns the best known strategy for a problem shape.
    [[nodiscard]] Inference::Mode best_strategy(const std::string& problemShape) const;

    /// Full evolution cycle: consolidate if needed, check degradation, prune.
    void evolve();

    [[nodiscard]] const std::vector<EvolutionRecord>& history() const noexcept {
        return history_;
    }

    [[nodiscard]] double average_confidence() const;
    [[nodiscard]] std::size_t revision_count() const noexcept { return revisions_; }

private:
    void record(std::string description, std::vector<ConceptId> affected, double before,
                double after, std::string kind);

    AtomStore& store_;
    MemoryEngine& memory_;
    Config config_;
    std::vector<EvolutionRecord> history_;
    std::vector<StrategyPreference> strategies_;
    std::uint64_t nextRecordId_{1};
    std::size_t revisions_{0};
    double baselineConfidence_{0.0};
};

}  // namespace nexus
