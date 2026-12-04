#pragma once

#include "infrastructure/ids.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace nexus {

/// Where a piece of knowledge came from. Provenance is mandatory for every atom
/// so the evolution engine can trace and revise beliefs.
struct Provenance {
    enum class Source {
        Unknown,
        UserInput,      ///< came from a human utterance
        Inference,      ///< produced by a reasoning engine
        Observation,    ///< produced by a prediction that was confirmed
        Import,         ///< loaded from an external knowledge file
        Synthesis,      ///< produced by cross-engine synthesis
        Evolution,      ///< produced by learning/consolidation
    };

    Source source{Source::Unknown};
    std::string detail;          ///< free-form origin description
    TraceId trace;               ///< id of the cognitive operation that created it
    std::vector<ConceptId> derived_from;  ///< concepts this was inferred from
    std::int64_t createdAtMs{0};

    [[nodiscard]] static Provenance user(std::string detail);
    [[nodiscard]] static Provenance inference(std::string detail);
    [[nodiscard]] static Provenance observation(std::string detail);
    [[nodiscard]] static Provenance synthesis(std::string detail);
    [[nodiscard]] static Provenance evolution(std::string detail);

    [[nodiscard]] std::string source_name() const;
};

/// Confidence is a calibrated belief strength in [0,1] plus the evidence mass
/// that supports it. Keeping both avoids the classic mistake of treating a
/// single observation as strong belief.
struct Confidence {
    double value{0.5};
    double mass{0.0};       ///< total weight of supporting evidence
    double volatility{0.0}; ///< how much this belief has been revised

    [[nodiscard]] static Confidence from_evidence(double positive, double negative);
    [[nodiscard]] Confidence revised_with(double positive, double negative) const;
    [[nodiscard]] bool is_confident(double threshold = 0.7) const noexcept {
        return value >= threshold;
    }
};

/// A cognitive state is the coarse mode the system is in. The self-organizing
/// layer uses it to decide which engines to activate.
enum class CognitiveState {
    Idle,
    Perceiving,    ///< semantic engine is interpreting input
    Recalling,     ///< memory engine is retrieving
    Reasoning,     ///< reasoning engine is inferring
    Predicting,    ///< prediction engine is simulating
    Discovering,   ///< discovery engine is recombining
    Deciding,      ///< decision engine is selecting
    Expressing,    ///< language engine is generating
    Learning,      ///< evolution engine is consolidating
    Failed,
};

[[nodiscard]] const char* to_string(CognitiveState state) noexcept;

/// Execution context threaded through every engine call. Carries cancellation,
/// tracing and the caller's cognitive state.
class ExecutionContext {
public:
    ExecutionContext();
    explicit ExecutionContext(TraceId trace);

    [[nodiscard]] TraceId trace() const noexcept { return trace_; }
    [[nodiscard]] CognitiveState state() const noexcept { return state_; }
    void set_state(CognitiveState state) noexcept { state_ = state; }

    [[nodiscard]] bool cancelled() const noexcept { return cancelled_; }
    void cancel() noexcept { cancelled_ = true; }

    [[nodiscard]] std::int64_t startedAtMs() const noexcept { return startedAtMs_; }
    [[nodiscard]] std::int64_t elapsed_ms() const noexcept;

    /// Budget guard: engines call this before doing expensive work.
    [[nodiscard]] bool budget_exhausted() const noexcept;
    void set_budget_ms(std::int64_t budgetMs) noexcept { budgetMs_ = budgetMs; }

private:
    TraceId trace_;
    CognitiveState state_{CognitiveState::Idle};
    bool cancelled_{false};
    std::int64_t startedAtMs_{0};
    std::int64_t budgetMs_{30000};
};

}  // namespace nexus
