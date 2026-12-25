#pragma once

// ---------------------------------------------------------------------------
// NEXUS Evaluation — Fase E7: informe final
//
// Aggregates every battery plus the stability suite into a single report with
// the 0..5 capability scale defined in the evaluation document. The scale has
// NUMERIC anchors on purpose: "consistente" without a number is not a
// measurement.
//
//   0  0% accuracy on every task
//   1  < 25% accuracy, or accuracy only on literal repetition
//   2  25-50% accuracy
//   3  50-75% accuracy
//   4  75-90% accuracy, including reserved tasks
//   5  > 90% accuracy on reserved tasks, reproducible, no regression
//
// The report never upgrades a level because a module exists. Only measured
// accuracy moves the number.
// ---------------------------------------------------------------------------

#include <string>
#include <vector>

#include "evaluation/benchmark.hpp"
#include "evaluation/stability.hpp"

namespace nexus::evaluation {

/// One dimension's score.
struct DimensionScore {
    std::string dimension;
    std::size_t tasks = 0;
    std::size_t passed = 0;
    double accuracy = 0.0;
    int level = 0;              // 0..5, from the anchors above
    std::string evidence;       // which battery produced it
};

/// The full E7 report.
struct FinalReport {
    std::string timestamp;
    std::vector<DimensionScore> dimensions;
    std::vector<BatteryReport> batteries;
    StabilityReport stability;

    /// Overall level: the minimum level across dimensions that have tasks.
    /// A system is only as general as its weakest measured dimension.
    [[nodiscard]] int overall_level() const;

    /// Mean accuracy across all tasks in all batteries.
    [[nodiscard]] double overall_accuracy() const;

    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string to_json() const;
    [[nodiscard]] std::string to_markdown() const;
};

/// Maps an accuracy in [0,1] to the 0..5 scale using the numeric anchors.
[[nodiscard]] int level_for(double accuracy);

/// Runs every battery plus the stability suite and builds the report.
[[nodiscard]] FinalReport run_final_evaluation(std::size_t stability_cycles = 100);

/// Writes the report. Returns false on IO failure.
bool write_final_report(const FinalReport& report, const std::string& path);

}  // namespace nexus::evaluation
