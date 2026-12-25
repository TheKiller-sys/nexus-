#include "cognitive_synthesis/synthesis.hpp"

#include "infrastructure/clock.hpp"
#include "infrastructure/log.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace nexus {

const char* to_string(EpistemicStatus s) {
    switch (s) {
        case EpistemicStatus::Known: return "known";
        case EpistemicStatus::Inferred: return "inferred";
        case EpistemicStatus::Unknown: return "unknown";
    }
    return "unknown";
}

std::string Thought::to_string() const {
    std::ostringstream out;
    out << "Thought(conf=" << static_cast<int>(confidence * 100) << "%, u="
        << static_cast<int>(uncertainty * 100) << "%, " << nexus::to_string(epistemic)
        << ", intuitions=" << intuitions.size()
        << ", verdicts=" << verdicts.size() << ", inferences=" << inferences.size();
    if (contested) out << ", contested";
    out << ") " << content;
    return out.str();
}

CognitiveSynthesis::CognitiveSynthesis(AtomStore& store, MemoryEngine& memory,
                                       ReasoningEngine& reasoning, IntuitiveCore& intuitive,
                                       AnalyticalCore& analytical, DecisionEngine& decision,
                                       Config config)
    : store_(store),
      memory_(memory),
      reasoning_(reasoning),
      intuitive_(intuitive),
      analytical_(analytical),
      decision_(decision),
      config_(std::move(config)) {}

double CognitiveSynthesis::aggregate_confidence(const Thought& thought) const {
    if (thought.verdicts.empty() && thought.inferences.empty()) return 0.0;

    double sum = 0.0;
    double weight = 0.0;

    for (const auto& v : thought.verdicts) {
        const double w = v.status == Verdict::Status::Accepted    ? 1.0
                         : v.status == Verdict::Status::Weakened  ? 0.6
                         : v.status == Verdict::Status::Rejected  ? 0.0
                                                                  : 0.2;
        sum += w;
        weight += 1.0;
    }
    for (const auto& inf : thought.inferences) {
        sum += inf.confidence;
        weight += 1.0;
    }
    if (weight <= 0.0) return 0.0;
    return std::clamp(sum / weight, 0.0, 1.0);
}

double CognitiveSynthesis::aggregate_uncertainty(const Thought& thought) const {
    if (thought.inferences.empty()) return 1.0;
    double mean = 0.0;
    for (const auto& inf : thought.inferences) mean += inf.confidence;
    mean /= static_cast<double>(thought.inferences.size());

    double variance = 0.0;
    for (const auto& inf : thought.inferences) {
        variance += (inf.confidence - mean) * (inf.confidence - mean);
    }
    variance /= static_cast<double>(thought.inferences.size());

    // Rejected verdicts increase uncertainty: something did not add up.
    double rejections = 0.0;
    for (const auto& v : thought.verdicts) {
        if (v.status == Verdict::Status::Rejected) rejections += 0.15;
    }
    return std::clamp(std::sqrt(variance) + rejections, 0.0, 1.0);
}

Thought CognitiveSynthesis::think(const std::vector<ConceptId>& seeds, ExecutionContext& ctx) {
    ++cycles_;
    Thought thought;
    thought.producedAtMs = now_ms();
    thought.concepts = seeds;

    // --- Phase 1: recall ---------------------------------------------------
    state_ = CognitiveState::Recalling;
    ctx.set_state(state_);
    const auto recalls = memory_.recall(seeds, 8);
    for (const auto& r : recalls) {
        if (r.conceptId.valid()) thought.concepts.push_back(r.conceptId);
    }
    // Deduplicate.
    std::sort(thought.concepts.begin(), thought.concepts.end(),
              [](ConceptId a, ConceptId b) { return a.value() < b.value(); });
    thought.concepts.erase(std::unique(thought.concepts.begin(), thought.concepts.end()),
                           thought.concepts.end());

    if (ctx.budget_exhausted()) {
        state_ = CognitiveState::Idle;
        thought.content = "presupuesto agotado durante el recuerdo";
        thought.uncertainty = 1.0;
        // §B: un presupuesto agotado no es una inferencia: es desconocimiento.
        // Marcar `Unknown` evita que el generador lo verbalice como conclusión.
        thought.epistemic = EpistemicStatus::Unknown;
        thought.confidence = 0.0;
        return thought;
    }

    // --- Phase 2: intuit ---------------------------------------------------
    state_ = CognitiveState::Discovering;
    ctx.set_state(state_);
    thought.intuitions = intuitive_.think(thought.concepts, 10);

    // --- Phase 3: verify ---------------------------------------------------
    state_ = CognitiveState::Reasoning;
    ctx.set_state(state_);
    thought.verdicts = analytical_.verify_all(thought.intuitions);

    // --- Phase 4: reason ---------------------------------------------------
    const auto reasoningResult = reasoning_.reason(thought.concepts);
    thought.inferences = reasoningResult.inferences;

    if (!reasoningResult.consistent) {
        thought.notes.push_back("se detectaron " +
                                std::to_string(reasoningResult.contradictions.size()) +
                                " contradicciones durante el razonamiento");
        thought.contested = true;
    }

    // --- Phase 5: decide ---------------------------------------------------
    if (!thought.inferences.empty()) {
        state_ = CognitiveState::Deciding;
        ctx.set_state(state_);

        std::vector<Alternative> alts;
        for (std::size_t i = 0; i < std::min<std::size_t>(thought.inferences.size(), 5); ++i) {
            const auto& inf = thought.inferences[i];
            Alternative alt;
            const Concept* c = store_.find(inf.conclusion);
            alt.label = c ? c->name() : inf.conclusion.str();
            alt.supporting = inf.premises;
            alt.expectedValue = inf.confidence;
            alt.risk = 1.0 - inf.confidence;
            alts.push_back(std::move(alt));
        }
        thought.decision = decision_.decide(alts);
    }

    // --- Phase 6: integrate ------------------------------------------------
    thought.confidence = aggregate_confidence(thought);
    thought.uncertainty = aggregate_uncertainty(thought);

    // Detect intuitive/analytical disagreement.
    std::size_t accepted = 0;
    std::size_t rejected = 0;
    for (const auto& v : thought.verdicts) {
        if (v.status == Verdict::Status::Accepted) ++accepted;
        if (v.status == Verdict::Status::Rejected) ++rejected;
    }
    const double margin = config_.get_double("synthesis.disagreement_margin", 0.15);
    if (accepted > 0 && rejected > 0 &&
        static_cast<double>(rejected) / static_cast<double>(accepted + rejected) > margin) {
        thought.contested = true;
        thought.notes.push_back("el núcleo analítico rechazó " + std::to_string(rejected) +
                                " de " + std::to_string(thought.verdicts.size()) +
                                " intuiciones");
    }

    // Compose the content string.
    std::ostringstream content;
    if (thought.decision) {
        content << thought.decision->rationale;
    } else if (!thought.inferences.empty()) {
        const Concept* c = store_.find(thought.inferences.front().conclusion);
        content << "la conclusión más fuerte es " << (c ? c->name() : "?");
    } else {
        content << "no se alcanzó ninguna conclusión";
    }
    thought.content = content.str();

    state_ = CognitiveState::Idle;
    ctx.set_state(state_);
    log_info("synthesis", thought.to_string());
    return thought;
}

Thought CognitiveSynthesis::resolve_disagreement(const Thought& thought, ExecutionContext& ctx) {
    Thought resolved = thought;
    if (!thought.contested) return resolved;

    const int maxRounds = config_.get_int("synthesis.max_rounds", 3);
    for (int round = 0; round < maxRounds; ++round) {
        if (ctx.budget_exhausted()) break;

        // Strategy: re-run reasoning with only the accepted intuitions as
        // premises. If the analytical core rejected an intuition, its concepts
        // are removed from the premise set.
        std::vector<ConceptId> filtered;
        for (std::size_t i = 0; i < thought.intuitions.size() && i < thought.verdicts.size(); ++i) {
            if (thought.verdicts[i].status == Verdict::Status::Rejected) continue;
            for (auto c : thought.intuitions[i].concepts) filtered.push_back(c);
        }
        if (filtered.empty()) break;

        const auto rerun = reasoning_.reason(filtered);
        if (rerun.consistent) {
            resolved.inferences = rerun.inferences;
            resolved.contested = false;
            resolved.notes.push_back("desacuerdo resuelto en la ronda " +
                                     std::to_string(round + 1) +
                                     " descartando intuiciones refutadas");
            resolved.confidence = aggregate_confidence(resolved);
            resolved.uncertainty = aggregate_uncertainty(resolved);
            return resolved;
        }
    }

    // Could not resolve: keep both readings and flag it.
    resolved.notes.push_back("desacuerdo no resuelto; se conservan ambas lecturas");
    resolved.confidence *= 0.8;
    resolved.uncertainty = std::min(1.0, resolved.uncertainty + 0.2);
    return resolved;
}

Thought CognitiveSynthesis::integrate(const std::vector<Thought>& thoughts) const {
    Thought out;
    out.producedAtMs = now_ms();
    if (thoughts.empty()) {
        out.content = "nada que integrar";
        out.uncertainty = 1.0;
        return out;
    }

    // Keep the single strongest inference from each thought.
    for (const auto& t : thoughts) {
        if (!t.inferences.empty()) out.inferences.push_back(t.inferences.front());
        for (auto c : t.concepts) out.concepts.push_back(c);
        for (const auto& note : t.notes) out.notes.push_back(note);
        if (t.contested) out.contested = true;
    }

    std::sort(out.concepts.begin(), out.concepts.end(),
              [](ConceptId a, ConceptId b) { return a.value() < b.value(); });
    out.concepts.erase(std::unique(out.concepts.begin(), out.concepts.end()), out.concepts.end());

    std::sort(out.inferences.begin(), out.inferences.end(),
              [](const Inference& a, const Inference& b) { return a.confidence > b.confidence; });

    // Integrated confidence: agreement between thoughts raises it.
    double sum = 0.0;
    for (const auto& t : thoughts) sum += t.confidence;
    const double mean = sum / static_cast<double>(thoughts.size());
    const double agreement = 1.0 - std::abs(thoughts.front().confidence - mean);
    out.confidence = std::clamp(mean * (0.7 + 0.3 * agreement), 0.0, 1.0);
    out.uncertainty = aggregate_uncertainty(out);

    if (!out.inferences.empty()) {
        const Concept* c = store_.find(out.inferences.front().conclusion);
        out.content = "conclusión integrada: " + std::string(c ? c->name() : "?");
    } else {
        out.content = "no se pudo integrar ninguna conclusión";
    }
    return out;
}

}  // namespace nexus
