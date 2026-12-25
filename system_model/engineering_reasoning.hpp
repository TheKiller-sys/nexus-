#pragma once

#include "cognitive_atoms/atom_store.hpp"
#include "domain_knowledge/semantic_programming.hpp"
#include "infrastructure/config.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// One file inside a project model.
struct ProjectFile {
    std::string path;         ///< relative path
    std::string language;     ///< detected language, empty when unknown
    std::size_t symbol_count{0};
    std::size_t dependency_count{0};
};

/// A dependency edge between two files or components of a project.
struct ProjectDependency {
    std::string from;
    std::string to;
    std::string kind;   ///< "import", "call", "inherit"
    bool resolved{false};///< true when `to` maps to a file in the project
};

/// Structural model of a whole project (§5.1). Built from a set of source
/// files, it holds the cross-file references that a per-file IR cannot see.
struct ProjectModel {
    std::string name;
    std::vector<ProjectFile> files;
    std::vector<ProjectDependency> dependencies;
    std::vector<ProgramIR> units;   ///< one IR per parsed file

    [[nodiscard]] std::size_t file_count() const noexcept { return files.size(); }
    [[nodiscard]] std::size_t total_symbols() const noexcept;
};

/// An architectural finding (§5.2). Every finding carries the evidence that
/// produced it so it can be audited, not just asserted.
struct ArchitecturalFinding {
    enum class Kind {
        HighCoupling,
        LowCohesion,
        Duplication,
        IsolatedComponent,
        CriticalPoint,
        Inconsistency,
        StructuralRisk,
    };

    Kind kind{Kind::StructuralRisk};
    std::string subject;
    std::string description;
    std::vector<std::string> evidence;
    double severity{0.5};

    [[nodiscard]] const char* kind_name() const noexcept;
};

/// Answer to the seven questions of §5.3.
struct ImpactAnalysis {
    std::string target;
    std::string responsibility;
    std::vector<std::string> dependents;      ///< who depends on the target
    std::vector<std::string> contracts;       ///< contracts that must hold
    std::vector<std::string> effects;         ///< what the change may cause
    std::vector<std::string> affected;        ///< parts that may break
    std::vector<std::string> verifications;   ///< checks required
    double confidence{0.5};
};

/// One causal hypothesis in a diagnosis (§5.4).
struct CausalHypothesis {
    std::string cause;
    std::vector<std::string> evidence;
    double confidence{0.5};
    bool discarded{false};
    std::string discard_reason;
};

/// Result of a causal diagnosis. The plan forbids collapsing to a single path,
/// so this keeps every candidate with its status.
struct Diagnosis {
    std::string symptom;
    std::vector<CausalHypothesis> hypotheses;
    std::vector<std::string> required_tests;
    std::optional<std::string> most_likely;
};

/// One node of a technical plan (§5.5).
struct PlanStep {
    std::string objective;
    std::vector<std::string> depends_on;   ///< objectives this step requires
    std::vector<std::string> constraints;
    std::vector<std::string> acceptance;   ///< acceptance criteria
    std::vector<std::string> risks;
    std::vector<std::string> verifications;
};

/// A technical plan with an explicit dependency graph.
struct TechnicalPlan {
    std::string goal;
    std::vector<PlanStep> steps;
    bool coherent{false};
    std::string coherence_note;
};

/// Engineering reasoning engine (§5). It reasons over software systems using
/// the project model and the semantic IR; it does not execute anything.
class EngineeringReasoningEngine {
public:
    explicit EngineeringReasoningEngine(Config config = default_config());

    // --- §5.1 Project model ------------------------------------------------
    /// Builds a project model from a list of (path, source) pairs. Files whose
    /// language has no adapter are recorded but not parsed.
    [[nodiscard]] ProjectModel build_model(
        const std::string& name,
        const std::vector<std::pair<std::string, std::string>>& files) const;

    // --- §5.2 Architecture -------------------------------------------------
    [[nodiscard]] std::vector<ArchitecturalFinding> analyze_architecture(
        const ProjectModel& model) const;

    /// Cohesion score of a module: fraction of its symbols that reference each
    /// other. Low cohesion means the module does unrelated things.
    [[nodiscard]] double cohesion_of(const ProjectModel& model,
                                     const std::string& file) const;

    /// Coupling score of a file: number of distinct files that depend on it or
    /// that it depends on, normalised by project size.
    [[nodiscard]] double coupling_of(const ProjectModel& model,
                                     const std::string& file) const;

    // --- §5.3 Change impact ------------------------------------------------
    [[nodiscard]] ImpactAnalysis impact_of_change(const ProjectModel& model,
                                                  const std::string& target) const;

    // --- §5.4 Causal diagnosis ---------------------------------------------
    /// Diagnoses a symptom using the knowledge store's causal edges plus the
    /// project structure. Returns every candidate cause, not just the first.
    [[nodiscard]] Diagnosis diagnose(const std::string& symptom,
                                     const ProjectModel* model = nullptr) const;

    // --- §5.5 Technical planning -------------------------------------------
    /// Turns a goal into a plan whose steps carry explicit dependencies.
    [[nodiscard]] TechnicalPlan plan(const std::string& goal,
                                     const std::vector<std::string>& subgoals) const;

    /// Checks that no step depends on a later step and that every dependency
    /// names an existing step.
    [[nodiscard]] bool validate_plan(const TechnicalPlan& plan) const;

private:
    Config config_;
    SemanticProgrammingEngine programming_;
};

}  // namespace nexus
