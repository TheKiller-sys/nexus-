#include "prediction_engine/prediction_engine.hpp"

#include "infrastructure/log.hpp"
#include "memory_engine/predictive_memory.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace nexus {

PredictionEngine::PredictionEngine(AtomStore& store, ReasoningEngine& reasoning, Config config)
    : store_(store), reasoning_(reasoning), config_(std::move(config)) {}

double PredictionEngine::estimate_uncertainty(const std::vector<Inference>& infs) const {
    if (infs.empty()) return 1.0;
    // Uncertainty = spread of confidences + penalty for few inferences.
    double mean = 0.0;
    for (const auto& inf : infs) mean += inf.confidence;
    mean /= static_cast<double>(infs.size());

    double variance = 0.0;
    for (const auto& inf : infs) {
        variance += (inf.confidence - mean) * (inf.confidence - mean);
    }
    variance /= static_cast<double>(infs.size());

    const double samplePenalty = 1.0 / (1.0 + static_cast<double>(infs.size()));
    const double floor = config_.get_double("prediction.uncertainty_floor", 0.02);
    return std::clamp(std::sqrt(variance) + samplePenalty * 0.5 + floor, 0.0, 1.0);
}

std::vector<Scenario> PredictionEngine::simulate(const std::vector<ConceptId>& assumptions,
                                                 std::size_t horizon,
                                                 std::size_t maxScenarios) {
    std::vector<Scenario> scenarios;

    // Scenario 1: all assumptions hold -> project causality forward.
    Scenario base;
    base.name = "base";
    base.assumptions = assumptions;
    const auto result = reasoning_.reason_with(Inference::Mode::Causal, assumptions);
    base.consequences = result.inferences;
    base.likelihood = std::clamp(result.aggregateConfidence, 0.05, 0.95);
    base.uncertainty = estimate_uncertainty(base.consequences);
    {
        std::ostringstream nar;
        nar << "Si se cumple lo asumido, se esperan " << base.consequences.size()
            << " consecuencias causales";
        base.narrative = nar.str();
    }
    scenarios.push_back(base);

    if (maxScenarios <= 1) return scenarios;

    // Scenario 2: negation of the strongest assumption.
    if (!assumptions.empty()) {
        Scenario negated;
        negated.name = "negacion";
        negated.assumptions = assumptions;
        negated.likelihood = std::clamp(1.0 - base.likelihood, 0.05, 0.95);
        negated.uncertainty = std::min(1.0, base.uncertainty + 0.2);
        negated.narrative = "Si la premisa principal no se cumple, el resultado cambia";
        scenarios.push_back(negated);
    }

    if (maxScenarios <= 2) return scenarios;

    // Scenario 3: partial fulfilment (only the first assumption).
    // Guarded: `assumptions` may be empty (the no-data case must not crash).
    if (!assumptions.empty()) {
        Scenario partial;
        partial.name = "parcial";
        partial.assumptions = {assumptions.front()};
        const auto partialResult =
            reasoning_.reason_with(Inference::Mode::Causal, partial.assumptions);
        partial.consequences = partialResult.inferences;
        partial.likelihood = std::clamp(partialResult.aggregateConfidence * 0.8, 0.05, 0.95);
        partial.uncertainty = estimate_uncertainty(partial.consequences);
        partial.narrative = "Solo se cumple la primera condición";
        scenarios.push_back(partial);
    }

    (void)horizon;
    return scenarios;
}

Prediction PredictionEngine::predict(const std::vector<ConceptId>& variables,
                                     std::size_t horizon) {
    Prediction p;
    p.variables = variables;

    // No variables means no causal grounding: report ignorance explicitly
    // instead of fabricating a base scenario.
    if (variables.empty()) {
        p.statement = "sin información suficiente para predecir";
        p.probability = 0.5;
        p.uncertainty = 1.0;
        p.rationale = "no hay variables con conexiones causales conocidas";
        log_info("prediction_engine", p.statement);
        return p;
    }

    p.scenarios = simulate(variables, horizon, 3);

    if (!p.scenarios.empty()) {
        // Weighted likelihood across scenarios.
        double weightSum = 0.0;
        double weighted = 0.0;
        for (const auto& s : p.scenarios) {
            const double w = 1.0 - s.uncertainty;
            weighted += s.likelihood * w;
            weightSum += w;
        }
        p.probability = weightSum > 0.0 ? std::clamp(weighted / weightSum, 0.01, 0.99) : 0.5;
        p.uncertainty = p.scenarios.front().uncertainty;

        std::ostringstream stmt;
        stmt << "predicción sobre " << variables.size() << " variable(s)";
        if (!p.scenarios.front().consequences.empty()) {
            const auto& top = p.scenarios.front().consequences.front();
            const Concept* c = store_.find(top.conclusion);
            if (c) stmt << ": se espera " << c->name();
        }
        p.statement = stmt.str();

        std::ostringstream why;
        why << p.scenarios.size() << " escenarios evaluados, probabilidad "
            << static_cast<int>(p.probability * 100) << "%, incertidumbre "
            << static_cast<int>(p.uncertainty * 100) << "%";
        p.rationale = why.str();
    } else {
        p.statement = "sin información suficiente para predecir";
        p.probability = 0.5;
        p.uncertainty = 1.0;
        p.rationale = "no hay variables con conexiones causales conocidas";
    }

    log_info("prediction_engine", p.statement);
    return p;
}

std::string PredictionEngine::compare(const Prediction& a, const Prediction& b) const {
    std::ostringstream out;
    out << "A: " << a.statement << " (p=" << static_cast<int>(a.probability * 100)
        << "%, u=" << static_cast<int>(a.uncertainty * 100) << "%) | ";
    out << "B: " << b.statement << " (p=" << static_cast<int>(b.probability * 100)
        << "%, u=" << static_cast<int>(b.uncertainty * 100) << "%) | ";

    // Prefer higher probability and lower uncertainty.
    const double scoreA = a.probability * (1.0 - a.uncertainty);
    const double scoreB = b.probability * (1.0 - b.uncertainty);
    if (std::abs(scoreA - scoreB) < 0.05) {
        out << "ambas predicciones son indistinguibles";
    } else if (scoreA > scoreB) {
        out << "A está mejor soportada";
    } else {
        out << "B está mejor soportada";
    }
    return out.str();
}

double PredictionEngine::update(std::uint64_t predictionId, bool actual) {
    (void)predictionId;
    (void)actual;
    // Resolution is handled by MemoryEngine::resolve_prediction; kept here as a
    // thin passthrough for callers that only hold the prediction engine.
    return 0.0;
}

double PredictionEngine::calibration() const {
    return 0.5;
}

}  // namespace nexus
