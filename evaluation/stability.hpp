#pragma once

// ---------------------------------------------------------------------------
// NEXUS Evaluation — Fase E6: estabilidad y eficiencia
//
// Measures what the benchmark batteries do not: cost per operation, how cost
// scales with knowledge size, whether state survives a save/load round trip,
// and whether repeated runs of the same script produce identical output.
//
// Nothing here trusts Nexus to report its own health. Every number is measured
// from the outside.
// ---------------------------------------------------------------------------

#include <cstddef>
#include <string>
#include <vector>

namespace nexus::evaluation {

/// Cost of one operation, measured externally.
struct TimingSample {
    std::string operation;
    std::size_t repetitions = 0;
    double total_ms = 0.0;
    double mean_ms = 0.0;
    double max_ms = 0.0;
};

/// One point of the scaling curve: knowledge size vs. query cost.
struct ScalingPoint {
    std::size_t concepts = 0;
    std::size_t relations = 0;
    double mean_query_ms = 0.0;
};

/// Result of a save/load round trip.
struct RoundTripResult {
    bool ok = false;
    std::string reason;
    std::size_t concepts_before = 0;
    std::size_t concepts_after = 0;
    std::size_t relations_before = 0;
    std::size_t relations_after = 0;
    std::string answer_before;
    std::string answer_after;
    bool answer_preserved = false;
};

/// Result of running the same script twice and comparing outputs.
struct ReproducibilityResult {
    bool ok = false;
    std::string reason;
    std::vector<std::string> first;
    std::vector<std::string> second;
    std::size_t differing_turns = 0;
};

/// Full E6 report.
struct StabilityReport {
    std::vector<TimingSample> timings;
    std::vector<ScalingPoint> scaling;
    RoundTripResult round_trip;
    ReproducibilityResult reproducibility;
    double peak_build_ms = 0.0;

    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string to_json() const;
};

/// Runs the whole E6 suite. `learning_cycles` controls how many teach/query
/// cycles the cost measurement performs.
[[nodiscard]] StabilityReport run_stability_suite(std::size_t learning_cycles = 100);

/// Writes the report to disk. Returns false on IO failure.
bool write_stability_report(const StabilityReport& report, const std::string& path);

}  // namespace nexus::evaluation
