#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "core/types.hpp"
#include "infrastructure/config.hpp"
#include "memory_engine/memory_engine.hpp"
#include "reasoning_engine/deductive.hpp"

#include <optional>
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

    /// Records an explicit user correction: the system said `wrong` and the
    /// user said it should be `correct`. This is the fastest learning channel
    /// in the architecture — one example, no retraining, full traceability.
    void record_correction(const std::string& input, const std::string& wrong,
                           const std::string& correct, const std::string& kind = "user");

    /// Corrections recorded so far, most recent last.
    struct Correction {
        std::string input;
        std::string wrong;
        std::string correct;
        std::string kind;
        std::int64_t timestampMs{0};
    };
    [[nodiscard]] const std::vector<Correction>& corrections() const noexcept {
        return corrections_;
    }
    [[nodiscard]] std::size_t correction_count() const noexcept { return corrections_.size(); }

    /// A contradiction the system noticed while learning: the same subject was
    /// asserted to be two different things. Resolution keeps the better
    /// supported belief and marks the other as superseded.
    struct ContradictionNote {
        ConceptId subject;
        ConceptId previous;
        ConceptId incoming;
        std::string resolution;  ///< "kept_previous", "kept_incoming", "ambiguous"
        std::string description;
    };

    /// Checks whether asserting `subject -> object` contradicts an existing
    /// IsA assertion. Returns the note when it does.
    [[nodiscard]] std::optional<ContradictionNote> check_conflict(ConceptId subject,
                                                                  ConceptId object) const;

    /// Records a detected contradiction and applies the resolution.
    void resolve_conflict(const ContradictionNote& note);

    /// Contradictions noticed so far, most recent last.
    [[nodiscard]] const std::vector<ContradictionNote>& conflicts() const noexcept {
        return conflicts_;
    }
    [[nodiscard]] std::size_t conflict_count() const noexcept { return conflicts_.size(); }

    [[nodiscard]] const std::vector<EvolutionRecord>& history() const noexcept {
        return history_;
    }

    [[nodiscard]] double average_confidence() const;
    [[nodiscard]] std::size_t revision_count() const noexcept { return revisions_; }

    /// Serializable snapshot of the evolution state. Persistence uses this to
    /// survive restarts without losing the learning loop.
    struct Snapshot {
        std::vector<EvolutionRecord> history;
        std::vector<StrategyPreference> strategies;
        std::vector<Correction> corrections;
        std::vector<ContradictionNote> conflicts;
        std::uint64_t nextRecordId{1};
        std::size_t revisions{0};
        double baselineConfidence{0.0};
    };

    [[nodiscard]] Snapshot snapshot() const;
    void restore(Snapshot s);

private:
    void record(std::string description, std::vector<ConceptId> affected, double before,
                double after, std::string kind);

    AtomStore& store_;
    MemoryEngine& memory_;
    Config config_;
    std::vector<EvolutionRecord> history_;
    std::vector<StrategyPreference> strategies_;
    std::vector<Correction> corrections_;
    std::vector<ContradictionNote> conflicts_;
    std::uint64_t nextRecordId_{1};
    std::size_t revisions_{0};
    double baselineConfidence_{0.0};
};

}  // namespace nexus
