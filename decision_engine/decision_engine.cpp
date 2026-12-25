#include "decision_engine/decision_engine.hpp"

#include "infrastructure/log.hpp"

#include <algorithm>
#include <sstream>

namespace nexus {

DecisionEngine::DecisionEngine(AtomStore& store, Config config)
    : store_(store),
      config_(std::move(config)),
      riskAversion_(config_.get_double("decision.risk_aversion", 0.5)) {}

Alternative DecisionEngine::from_hypothesis(HypothesisId id) const {
    Alternative alt;
    const Hypothesis* h = store_.find(id);
    if (!h) return alt;

    alt.label = h->statement();
    alt.supporting = h->subjects();
    alt.confidence = h->confidence().value;

    for (auto eid : h->evidence()) {
        const Evidence* e = store_.find(eid);
        if (!e) continue;
        if (e->signed_strength() > 0) {
            alt.expectedValue += e->strength();
        } else {
            alt.risk += e->strength();
        }
    }
    alt.expectedValue = std::clamp(alt.expectedValue / 3.0, 0.0, 1.0);
    alt.risk = std::clamp(alt.risk / 3.0, 0.0, 1.0);
    return alt;
}

void DecisionEngine::score(Alternative& alt) const {
    // Confidence: derived from evidence when the caller supplied support and
    // opposition; otherwise the caller's own confidence is kept. Overwriting a
    // confidence the caller set explicitly would silently discard information
    // the engine never had access to.
    const double support = static_cast<double>(alt.supporting.size());
    const double opposition = static_cast<double>(alt.opposing.size());
    if (support + opposition > 0.0) {
        alt.confidence = (support + 1.0) / (support + opposition + 2.0);
    }

    // Cost: number of concepts that would have to be revised.
    alt.cost = std::clamp(opposition / (support + opposition + 1.0), 0.0, 1.0);
}

double DecisionEngine::utility(const Alternative& alt) const {
    // Utility = weighted expected value, penalized by risk, cost and impact.
    // The weights come from the active profile, so the same alternatives can
    // yield different decisions for different problem shapes — and the
    // rationale says which profile was used.
    const double riskPenalty = alt.risk * weightRisk_;
    const double costPenalty = alt.cost * weightCost_;
    const double impactPenalty = alt.impact * weightImpact_;
    return alt.expectedValue * alt.confidence * weightConfidence_ - riskPenalty -
           costPenalty - impactPenalty;
}

void DecisionEngine::adapt_criteria(ProblemShape shape) {
    // Each profile is an explicit, inspectable weighting. The point is not that
    // NEXUS has better taste than a language model, but that its taste is
    // readable and can be argued with.
    switch (shape) {
        case ProblemShape::Classification:
            profile_ = "clasificación: prioriza confianza";
            weightConfidence_ = 1.4;
            weightRisk_ = 0.6;
            weightCost_ = 0.3;
            weightImpact_ = 0.2;
            break;
        case ProblemShape::Prediction:
            profile_ = "predicción: prioriza riesgo";
            weightConfidence_ = 1.0;
            weightRisk_ = 1.5;
            weightCost_ = 0.2;
            weightImpact_ = 0.4;
            break;
        case ProblemShape::Discovery:
            // Discovery is about surfacing promising options, so risk and cost
            // weigh little and expected value dominates. A bold-but-risky idea
            // should win over a safe-but-modest one.
            profile_ = "descubrimiento: prioriza novedad sobre coste";
            weightConfidence_ = 0.7;
            weightRisk_ = 0.2;
            weightCost_ = 0.1;
            weightImpact_ = 0.1;
            break;
        case ProblemShape::Explanation:
            profile_ = "explicación: prioriza cobertura causal";
            weightConfidence_ = 1.1;
            weightRisk_ = 0.5;
            weightCost_ = 0.4;
            weightImpact_ = 0.3;
            break;
        default:
            profile_ = "equilibrado";
            weightConfidence_ = 1.0;
            weightRisk_ = riskAversion_;
            weightCost_ = 0.3;
            weightImpact_ = 0.3;
            break;
    }
    log_debug("decision_engine", "perfil adaptado: " + profile_);
}

Decision DecisionEngine::decide(const std::vector<Alternative>& alternatives) {
    Decision decision;
    decision.considered = alternatives;

    if (alternatives.empty()) {
        decision.rationale = "no hay alternativas que evaluar";
        decision.confidence = 0.0;
        decision.needs_review = true;
        return decision;
    }

    double bestUtility = -1e9;
    std::size_t bestIdx = 0;
    for (std::size_t i = 0; i < alternatives.size(); ++i) {
        Alternative scored = alternatives[i];
        score(scored);
        decision.considered[i] = scored;
        const double u = utility(scored);
        if (u > bestUtility) {
            bestUtility = u;
            bestIdx = i;
        }
    }

    decision.chosen = decision.considered[bestIdx];
    decision.confidence = decision.chosen.confidence;

    // Margin to the runner-up: a narrow margin means the decision is fragile.
    double secondBest = -1e9;
    for (std::size_t i = 0; i < decision.considered.size(); ++i) {
        if (i == bestIdx) continue;
        secondBest = std::max(secondBest, utility(decision.considered[i]));
    }
    const double margin = secondBest > -1e8 ? bestUtility - secondBest : 1.0;

    std::ostringstream why;
    why << "elegida '" << decision.chosen.label << "' con utilidad "
        << static_cast<int>(bestUtility * 100) << "/100";
    why << " [perfil: " << profile_ << "]";
    if (secondBest > -1e8) {
        why << ", margen " << static_cast<int>(margin * 100) << " puntos sobre la siguiente";
    }
    decision.rationale = why.str();

    if (margin < 0.1) {
        decision.caveats.push_back("margen estrecho: la decisión es frágil");
        decision.needs_review = true;
    }
    if (decision.chosen.risk > 0.6) {
        decision.caveats.push_back("riesgo elevado de la alternativa elegida");
    }
    if (decision.confidence < config_.get_double("decision.confidence_threshold", 0.6)) {
        decision.caveats.push_back("confianza por debajo del umbral");
        decision.needs_review = true;
    }

    log_info("decision_engine", decision.rationale);
    return decision;
}

Decision DecisionEngine::decide_hypothesis(const std::vector<HypothesisId>& candidates) {
    std::vector<Alternative> alts;
    alts.reserve(candidates.size());
    for (auto id : candidates) {
        alts.push_back(from_hypothesis(id));
    }
    return decide(alts);
}

Decision DecisionEngine::review(const Decision& previous,
                                const std::vector<Alternative>& updated) {
    Decision fresh = decide(updated);
    if (fresh.chosen.label != previous.chosen.label) {
        fresh.caveats.push_back("la decisión cambió respecto a la revisión anterior");
        fresh.needs_review = true;
    } else {
        fresh.caveats.push_back("la decisión se mantiene estable");
    }
    return fresh;
}

}  // namespace nexus
