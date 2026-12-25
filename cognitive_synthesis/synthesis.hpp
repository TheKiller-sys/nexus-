#pragma once

#include "analytical_core/analytical_core.hpp"
#include "cognitive_atoms/atom_store.hpp"
#include "decision_engine/decision_engine.hpp"
#include "intuitive_core/intuitive_core.hpp"
#include "memory_engine/memory_engine.hpp"
#include "reasoning_engine/reasoning_engine.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// How much the system actually knows about its own conclusion.
/// Known    = backed by explicit graph evidence (IsA / Property / Cause edge).
/// Inferred = derived through reasoning, no direct edge.
/// Unknown  = no evidence at all; the system must say so instead of guessing.
enum class EpistemicStatus { Known, Inferred, Unknown };

[[nodiscard]] const char* to_string(EpistemicStatus s);

/// A thought: the integrated product of intuitive + analytical processing.
struct Thought {
    std::string content;
    std::vector<ConceptId> concepts;
    std::vector<Intuition> intuitions;
    std::vector<Verdict> verdicts;
    std::vector<Inference> inferences;
    std::optional<Decision> decision;

    double confidence{0.0};
    double uncertainty{0.0};
    bool contested{false};      ///< intuitive and analytical disagree
    EpistemicStatus epistemic{EpistemicStatus::Inferred};
    std::vector<std::string> notes;
    std::int64_t producedAtMs{0};

    [[nodiscard]] std::string to_string() const;
};

/// The cognitive coordinator. Runs the full cycle: perceive -> recall ->
/// intuit -> verify -> reason -> decide -> integrate. This is where the
/// architecture becomes a single thinking system instead of a bag of engines.
class CognitiveSynthesis {
public:
    CognitiveSynthesis(AtomStore& store, MemoryEngine& memory, ReasoningEngine& reasoning,
                       IntuitiveCore& intuitive, AnalyticalCore& analytical,
                       DecisionEngine& decision, Config config = default_config());

    /// Full cognitive cycle over a set of seed concepts.
    [[nodiscard]] Thought think(const std::vector<ConceptId>& seeds,
                                ExecutionContext& ctx);

    /// Resolves disagreement between intuitive and analytical cores.
    [[nodiscard]] Thought resolve_disagreement(const Thought& thought, ExecutionContext& ctx);

    /// Integrates multiple thoughts into one, keeping the strongest conclusions.
    [[nodiscard]] Thought integrate(const std::vector<Thought>& thoughts) const;

    /// Returns the cognitive state the coordinator is currently in.
    [[nodiscard]] CognitiveState state() const noexcept { return state_; }

    /// Number of cycles run so far.
    [[nodiscard]] std::uint64_t cycles() const noexcept { return cycles_; }

private:
    [[nodiscard]] double aggregate_confidence(const Thought& thought) const;
    [[nodiscard]] double aggregate_uncertainty(const Thought& thought) const;

    AtomStore& store_;
    MemoryEngine& memory_;
    ReasoningEngine& reasoning_;
    IntuitiveCore& intuitive_;
    AnalyticalCore& analytical_;
    DecisionEngine& decision_;
    Config config_;
    CognitiveState state_{CognitiveState::Idle};
    std::uint64_t cycles_{0};
};

}  // namespace nexus
