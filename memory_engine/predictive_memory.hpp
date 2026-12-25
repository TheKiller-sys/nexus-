#pragma once

#include "cognitive_atoms/atom_store.hpp"

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// A prediction the system made, plus whether it turned out right.
struct PredictionRecord {
    std::uint64_t id{0};
    std::string statement;
    std::vector<ConceptId> context;
    double predictedProbability{0.5};
    std::optional<bool> actualOutcome;
    double error{0.0};
    std::int64_t createdAtMs{0};
    std::int64_t resolvedAtMs{0};
};

/// Predictive memory: keeps a history of predictions so the system can learn
/// from its own accuracy. This is the feedback loop for calibration.
class PredictiveMemory {
public:
    std::uint64_t record(std::string statement, std::vector<ConceptId> context,
                         double probability);

    /// Marks a prediction as resolved and computes its absolute error.
    bool resolve(std::uint64_t id, bool actual);

    /// Mean absolute error over resolved predictions. Lower is better.
    [[nodiscard]] double calibration_error() const;

    /// Accuracy over resolved predictions (fraction within 0.25 of the truth).
    [[nodiscard]] double accuracy(double tolerance = 0.25) const;

    /// Historical accuracy for predictions sharing a concept context.
    [[nodiscard]] double accuracy_for(const std::vector<ConceptId>& context,
                                      double tolerance = 0.25) const;

    [[nodiscard]] std::vector<PredictionRecord> recent(std::size_t limit = 10) const;
    [[nodiscard]] std::size_t resolved_count() const;

    /// Restores a prediction record verbatim, preserving its id, outcome and
    /// error. Used by persistence so calibration history survives a restart.
    void restore(PredictionRecord record);

private:
    std::deque<PredictionRecord> records_;
    std::uint64_t nextId_{1};
    static constexpr std::size_t kCapacity = 5000;
};

}  // namespace nexus
