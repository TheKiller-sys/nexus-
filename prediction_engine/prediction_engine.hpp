#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "infrastructure/config.hpp"
#include "reasoning_engine/reasoning_engine.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// A single simulated scenario: a set of assumed facts plus the predicted
/// consequences.
struct Scenario {
    std::string name;
    std::vector<ConceptId> assumptions;
    std::vector<Inference> consequences;
    double likelihood{0.5};
    double uncertainty{0.5};
    std::string narrative;
};

/// The output of a prediction run.
struct Prediction {
    std::string statement;
    double probability{0.5};
    double uncertainty{0.5};
    std::vector<Scenario> scenarios;
    std::vector<ConceptId> variables;
    std::uint64_t memoryRecordId{0};
    std::string rationale;
};

/// Prediction engine: turns knowledge into expectations about what will happen.
/// It identifies variables, projects causal chains forward, builds competing
/// scenarios and quantifies uncertainty.
class PredictionEngine {
public:
    PredictionEngine(AtomStore& store, ReasoningEngine& reasoning,
                     Config config = default_config());

    /// Predicts the most likely outcome of a situation described by its
    /// variables. Records the prediction in predictive memory for later
    /// calibration.
    [[nodiscard]] Prediction predict(const std::vector<ConceptId>& variables,
                                     std::size_t horizon = 3);

    /// Builds competing scenarios around an intervention.
    [[nodiscard]] std::vector<Scenario> simulate(const std::vector<ConceptId>& assumptions,
                                                 std::size_t horizon = 3,
                                                 std::size_t maxScenarios = 3);

    /// Compares two predictions and reports which is better supported.
    [[nodiscard]] std::string compare(const Prediction& a, const Prediction& b) const;

    /// Updates a prediction with an observed outcome, returning the error.
    double update(std::uint64_t predictionId, bool actual);

    /// Historical calibration of the engine.
    [[nodiscard]] double calibration() const;

    /// Number of predictions issued so far. Real counter, not an estimate.
    [[nodiscard]] std::size_t prediction_count() const noexcept { return lastPredictionId_; }

    /// Counterfactual: what would happen to `query` if `changed` held value
    /// `newValue` instead of its current one. Returns the delta and the causal
    /// chain that justifies it. This is simulation over the graph, not
    /// narration about it.
    struct Counterfactual {
        ConceptId changed;
        double previousValue{0.5};
        double newValue{0.5};
        ConceptId query;
        double baseline{0.5};
        double counterfactual{0.5};
        double delta{0.0};
        std::vector<ConceptId> causalChain;
        std::string narrative;
    };
    [[nodiscard]] Counterfactual what_if(ConceptId changed, double newValue, ConceptId query,
                                         std::size_t horizon = 3) const;

private:
    [[nodiscard]] double estimate_uncertainty(const std::vector<Inference>& infs) const;

    AtomStore& store_;
    ReasoningEngine& reasoning_;
    Config config_;
    std::uint64_t lastPredictionId_{0};
};

}  // namespace nexus
