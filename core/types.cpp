#include "core/types.hpp"

#include "infrastructure/clock.hpp"

#include <algorithm>
#include <cmath>

namespace nexus {

Provenance Provenance::user(std::string detail) {
    Provenance p;
    p.source = Source::UserInput;
    p.detail = std::move(detail);
    p.createdAtMs = now_ms();
    return p;
}

Provenance Provenance::inference(std::string detail) {
    Provenance p;
    p.source = Source::Inference;
    p.detail = std::move(detail);
    p.createdAtMs = now_ms();
    return p;
}

Provenance Provenance::observation(std::string detail) {
    Provenance p;
    p.source = Source::Observation;
    p.detail = std::move(detail);
    p.createdAtMs = now_ms();
    return p;
}

Provenance Provenance::synthesis(std::string detail) {
    Provenance p;
    p.source = Source::Synthesis;
    p.detail = std::move(detail);
    p.createdAtMs = now_ms();
    return p;
}

Provenance Provenance::evolution(std::string detail) {
    Provenance p;
    p.source = Source::Evolution;
    p.detail = std::move(detail);
    p.createdAtMs = now_ms();
    return p;
}

std::string Provenance::source_name() const {
    switch (source) {
        case Source::UserInput: return "user";
        case Source::Inference: return "inference";
        case Source::Observation: return "observation";
        case Source::Import: return "import";
        case Source::Synthesis: return "synthesis";
        case Source::Evolution: return "evolution";
        case Source::Unknown: return "unknown";
    }
    return "unknown";
}

Confidence Confidence::from_evidence(double positive, double negative) {
    Confidence c;
    const double total = positive + negative;
    if (total <= 0.0) {
        c.value = 0.5;
        c.mass = 0.0;
        return c;
    }
    // Laplace-smoothed ratio: avoids full certainty from a single observation.
    c.value = (positive + 1.0) / (total + 2.0);
    c.mass = total;
    return c;
}

Confidence Confidence::revised_with(double positive, double negative) const {
    Confidence out;
    const double prior_weight = std::max(mass, 1e-9);
    const double prior_positive = value * prior_weight;
    const double prior_negative = (1.0 - value) * prior_weight;
    const double total = prior_positive + prior_negative + positive + negative;
    out.value = (prior_positive + positive + 1.0) / (total + 2.0);
    out.mass = total;
    out.volatility = std::min(1.0, std::abs(out.value - value) * 2.0);
    return out;
}

const char* to_string(CognitiveState state) noexcept {
    switch (state) {
        case CognitiveState::Idle: return "idle";
        case CognitiveState::Perceiving: return "perceiving";
        case CognitiveState::Recalling: return "recalling";
        case CognitiveState::Reasoning: return "reasoning";
        case CognitiveState::Predicting: return "predicting";
        case CognitiveState::Discovering: return "discovering";
        case CognitiveState::Deciding: return "deciding";
        case CognitiveState::Expressing: return "expressing";
        case CognitiveState::Learning: return "learning";
        case CognitiveState::Failed: return "failed";
    }
    return "unknown";
}

ExecutionContext::ExecutionContext() : trace_(next_id<TraceTag>()), startedAtMs_(now_ms()) {}

ExecutionContext::ExecutionContext(TraceId trace) : trace_(trace), startedAtMs_(now_ms()) {}

std::int64_t ExecutionContext::elapsed_ms() const noexcept {
    return now_ms() - startedAtMs_;
}

bool ExecutionContext::budget_exhausted() const noexcept {
    // A budget of zero (or negative) means "no budget at all": it is exhausted
    // from the start. Without this guard, `elapsed_ms() > 0` is false during the
    // first millisecond and a zero budget would look available.
    if (budgetMs_ <= 0) return true;
    return cancelled_ || elapsed_ms() > budgetMs_;
}

}  // namespace nexus
