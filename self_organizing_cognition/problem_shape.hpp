#pragma once

namespace nexus {

/// Coarse shape of a problem. Lives in its own header so both the decision
/// engine and the self-organizing layer can depend on it without a cycle.
enum class ProblemShape {
    Unknown,
    Classification,   ///< "what kind of thing is X?"
    Explanation,      ///< "why did X happen?"
    Prediction,       ///< "what will happen?"
    Comparison,       ///< "how does X differ from Y?"
    Discovery,        ///< "what could be related to X?"
    Verification,     ///< "is X true?"
    Definition,       ///< "what is X?"
    Generalization,   ///< "what do X, Y, Z have in common?"
    // --- Shapes added in §7.1: engineering and synthesis problems ----------
    ArchitecturalAnalysis,  ///< "how is this project structured?"
    CodeComprehension,      ///< "what does this component do?"
    ModificationImpact,     ///< "what breaks if I change X?"
    Synthesis,              ///< "write / generate code for X"
    Diagnosis,              ///< "why does this fail?"
    Planning,               ///< "how do I get from here to X?"
};

[[nodiscard]] const char* to_string(ProblemShape shape) noexcept;

}  // namespace nexus
