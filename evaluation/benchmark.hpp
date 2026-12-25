#pragma once

// ---------------------------------------------------------------------------
// NEXUS Evaluation — Benchmark harness (Fases E1..E6)
//
// Runs a battery of tasks against a fresh Nexus instance, records the exact
// input, the exact output, the independent verifier verdict and the wall
// clock time. Produces a machine readable report.
//
// The harness never trusts the system under evaluation. Every verdict comes
// from an evaluation::Verifier, never from Nexus itself.
// ---------------------------------------------------------------------------

#include <string>
#include <vector>

#include "evaluation/verifier.hpp"

namespace nexus::evaluation {

/// One benchmark task: what we ask, what we expect, how we check it.
///
/// A task may be single turn (`input`) or a sequence of turns (`turns`). When
/// `turns` is non-empty the runner keeps one Nexus instance alive across all
/// of them and verifies only the LAST response. That is how teaching-then-
/// asking tasks are expressed: earlier turns teach, the final turn is graded.
struct BenchmarkTask {
    std::string id;
    std::string dimension;      // "comprehension", "deduction", ...
    std::string description;
    std::string input;          // single-turn input, or last turn if `turns` set
    std::string expected;       // what a correct answer looks like
    std::string verifier;       // "syntax" | "rule" | "schema" | "projection" | "contains"
    std::string verifier_spec;  // spec handed to the verifier
    std::vector<std::string> turns;  // optional multi-turn script; last turn is graded
};

/// Result of running one task.
struct TaskResult {
    std::string id;
    std::string dimension;
    std::string input;
    std::string output;
    bool valid = false;
    std::string verifier_reason;
    std::vector<std::string> violations;
    double elapsed_ms = 0.0;
};

/// Aggregate over a battery.
struct BatteryReport {
    std::string version;
    std::string timestamp;
    std::vector<TaskResult> results;

    [[nodiscard]] size_t total() const { return results.size(); }
    [[nodiscard]] size_t passed() const;
    [[nodiscard]] double accuracy() const;

    /// Per-dimension accuracy, in insertion order of first appearance.
    [[nodiscard]] std::vector<std::pair<std::string, double>> by_dimension() const;

    /// Human readable summary.
    [[nodiscard]] std::string summary() const;

    /// JSON serialisation (hand written, no external dependency).
    [[nodiscard]] std::string to_json() const;
};

/// Runs tasks against a fresh Nexus instance per task (isolation).
class BenchmarkRunner {
public:
    /// Executes one task. Creates a clean Nexus, feeds the input (or the turn
/// sequence), captures the final response, verifies it independently.
    [[nodiscard]] TaskResult run_one(const BenchmarkTask& task) const;

    /// Executes a whole battery.
    [[nodiscard]] BatteryReport run(const std::vector<BenchmarkTask>& tasks,
                                    const std::string& version) const;
};

/// Built-in batteries. Each returns tasks for one phase.
[[nodiscard]] std::vector<BenchmarkTask> baseline_battery();
[[nodiscard]] std::vector<BenchmarkTask> cognition_battery();
[[nodiscard]] std::vector<BenchmarkTask> learning_battery();
[[nodiscard]] std::vector<BenchmarkTask> autonomy_battery();
[[nodiscard]] std::vector<BenchmarkTask> aetherlang_battery();

// --- Fase 8 (plan maestro §8) — una batería por capacidad nueva ---------------

/// §8.1 Generalización: invariantes, abstracción jerárquica y transferencia.
[[nodiscard]] std::vector<BenchmarkTask> generalization_battery();

/// §8.1 Comprensión de código: adaptadores de lenguaje y extracción de símbolos.
[[nodiscard]] std::vector<BenchmarkTask> code_comprehension_battery();

/// §8.1 Análisis arquitectónico sobre un modelo de proyecto real.
[[nodiscard]] std::vector<BenchmarkTask> architecture_battery();

/// §8.1 Diagnóstico causal con múltiples hipótesis.
[[nodiscard]] std::vector<BenchmarkTask> diagnosis_battery();

/// §8.1 Planificación técnica con dependencias ordenadas.
[[nodiscard]] std::vector<BenchmarkTask> planning_battery();

/// §8.1 Síntesis composicional verificada contra el adaptador del lenguaje.
[[nodiscard]] std::vector<BenchmarkTask> synthesis_battery();

/// §8.2 Falsos positivos: el sistema debe declarar ignorancia, no inventar.
[[nodiscard]] std::vector<BenchmarkTask> false_positive_battery();

/// §Fase 6 — Pipeline desacoplado: intención → AST → emisor → verificación.
[[nodiscard]] std::vector<BenchmarkTask> synthesis_pipeline_battery();

/// §Fase 6 del plan de composición — camino nativo (retrieval + decompose +
/// compose). Distinto de `synthesis_pipeline_battery`, que mide el solver de
/// 8 shapes.
[[nodiscard]] std::vector<BenchmarkTask> conceptual_synthesis_battery();

/// Writes a report to disk. Returns false on IO failure.
bool write_report(const BatteryReport& report, const std::string& path);

}  // namespace nexus::evaluation
