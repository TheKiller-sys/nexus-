#include "self_organizing_cognition/self_organizing.hpp"

#include "infrastructure/clock.hpp"
#include "infrastructure/log.hpp"

#include <algorithm>
#include <sstream>

namespace nexus {

const char* to_string(ProblemShape shape) noexcept {
    switch (shape) {
        case ProblemShape::Unknown: return "unknown";
        case ProblemShape::Classification: return "classification";
        case ProblemShape::Explanation: return "explanation";
        case ProblemShape::Prediction: return "prediction";
        case ProblemShape::Comparison: return "comparison";
        case ProblemShape::Discovery: return "discovery";
        case ProblemShape::Verification: return "verification";
        case ProblemShape::Definition: return "definition";
    }
    return "unknown";
}

SelfOrganizingCognition::SelfOrganizingCognition(AtomStore& store, CognitiveSynthesis& synthesis,
                                                 Config config)
    : store_(store), synthesis_(synthesis), config_(std::move(config)) {}

ProblemShape SelfOrganizingCognition::classify(const std::vector<ConceptId>& seeds,
                                               const std::string& text) const {
    const std::string lower = canonicalize(text);

    auto has = [&](const char* needle) { return lower.find(needle) != std::string::npos; };

    if (has("por que") || has("que causa") || has("explica")) return ProblemShape::Explanation;
    if (has("que pasara") || has("que pasaria") || has("predecir")) return ProblemShape::Prediction;
    if (has("diferencia") || has("se parece") || has("compara")) return ProblemShape::Comparison;
    if (has("que es") || has("define") || has("definicion")) return ProblemShape::Definition;
    if (has("es cierto") || has("es verdad") || has("verifica")) return ProblemShape::Verification;
    if (has("relacionado") || has("que podria") || has("descubre")) return ProblemShape::Discovery;
    if (has("que tipo") || has("que clase") || has("como se clasifica")) {
        return ProblemShape::Classification;
    }

    // Fall back to graph shape: a lone concept with many is-a parents is a
    // classification problem; a concept with many causes is an explanation.
    if (seeds.size() == 1) {
        const auto out = store_.out_edges(seeds.front());
        std::size_t isa = 0;
        std::size_t cause = 0;
        for (auto rid : out) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            if (r->kind() == RelationKind::IsA) ++isa;
            if (r->kind() == RelationKind::Cause) ++cause;
        }
        if (isa > cause && isa > 0) return ProblemShape::Classification;
        if (cause > 0) return ProblemShape::Explanation;
    }
    if (seeds.size() > 3) return ProblemShape::Discovery;

    return ProblemShape::Unknown;
}

CognitiveRoute SelfOrganizingCognition::plan(ProblemShape shape) const {
    CognitiveRoute route;
    route.shape = shape;

    switch (shape) {
        case ProblemShape::Classification:
            route.modes = {Inference::Mode::Deductive, Inference::Mode::Inductive};
            route.useIntuitive = false;
            route.useAnalytical = true;
            route.budgetMs = 2000;
            route.rationale = "clasificar requiere deducción taxonómica, no intuición";
            break;
        case ProblemShape::Explanation:
            route.modes = {Inference::Mode::Abductive, Inference::Mode::Causal,
                           Inference::Mode::Deductive};
            route.useIntuitive = true;
            route.useAnalytical = true;
            route.budgetMs = 5000;
            route.rationale = "explicar requiere abducción seguida de verificación causal";
            break;
        case ProblemShape::Prediction:
            route.modes = {Inference::Mode::Causal, Inference::Mode::Probabilistic};
            route.useIntuitive = true;
            route.useAnalytical = true;
            route.usePrediction = true;
            route.budgetMs = 8000;
            route.rationale = "predecir requiere proyección causal y cuantificación";
            break;
        case ProblemShape::Comparison:
            route.modes = {Inference::Mode::Analogical, Inference::Mode::Deductive};
            route.useIntuitive = true;
            route.useAnalytical = true;
            route.budgetMs = 3000;
            route.rationale = "comparar requiere mapeo estructural";
            break;
        case ProblemShape::Discovery:
            route.modes = {Inference::Mode::Analogical, Inference::Mode::Inductive};
            route.useIntuitive = true;
            route.useAnalytical = true;
            route.useDiscovery = true;
            route.budgetMs = 10000;
            route.rationale = "descubrir requiere exploración amplia y tolerancia a ruido";
            break;
        case ProblemShape::Verification:
            route.modes = {Inference::Mode::Deductive, Inference::Mode::Probabilistic};
            route.useIntuitive = false;
            route.useAnalytical = true;
            route.budgetMs = 4000;
            route.rationale = "verificar exige rigor: se desactiva la intuición";
            break;
        case ProblemShape::Definition:
            route.modes = {Inference::Mode::Deductive};
            route.useIntuitive = false;
            route.useAnalytical = true;
            route.budgetMs = 1500;
            route.rationale = "definir es una consulta directa al grafo";
            break;
        case ProblemShape::Unknown:
            route.modes = {Inference::Mode::Deductive, Inference::Mode::Abductive,
                           Inference::Mode::Analogical};
            route.useIntuitive = true;
            route.useAnalytical = true;
            route.budgetMs = 6000;
            route.rationale = "problema no clasificado: ruta mixta con presupuesto amplio";
            break;
    }
    return route;
}

Thought SelfOrganizingCognition::solve(const std::vector<ConceptId>& seeds,
                                       const std::string& text, ExecutionContext& ctx) {
    const ProblemShape shape = classify(seeds, text);
    const CognitiveRoute route = plan(shape);

    ctx.set_budget_ms(route.budgetMs);
    const std::int64_t start = now_steady_ns();

    Thought thought = synthesis_.think(seeds, ctx);

    if (thought.contested && route.useAnalytical) {
        thought = synthesis_.resolve_disagreement(thought, ctx);
    }

    const std::int64_t elapsed = (now_steady_ns() - start) / 1000000;
    const bool success = thought.confidence > 0.3 && !thought.contested;
    record_cycle(shape, elapsed, success);

    log_info("self_organizing", "problema " + std::string(nexus::to_string(shape)) + " resuelto en " +
                                    std::to_string(elapsed) + "ms (" +
                                    (success ? "ok" : "degradado") + ")");
    return thought;
}

Thought SelfOrganizingCognition::reorganize(const CognitiveRoute& failed, const Thought& previous,
                                            ExecutionContext& ctx) {
    // Widen the route: add modes that were not tried and increase the budget.
    CognitiveRoute wider = failed;
    wider.budgetMs = failed.budgetMs * 2;
    wider.useIntuitive = true;
    wider.useDiscovery = true;

    if (std::find(wider.modes.begin(), wider.modes.end(), Inference::Mode::Analogical) ==
        wider.modes.end()) {
        wider.modes.push_back(Inference::Mode::Analogical);
    }
    if (std::find(wider.modes.begin(), wider.modes.end(), Inference::Mode::Abductive) ==
        wider.modes.end()) {
        wider.modes.push_back(Inference::Mode::Abductive);
    }

    ctx.set_budget_ms(wider.budgetMs);
    Thought retried = synthesis_.think(previous.concepts, ctx);
    retried.notes.push_back("reorganización: se amplió la ruta cognitiva tras un ciclo débil");
    return retried;
}

void SelfOrganizingCognition::record_cycle(ProblemShape shape, std::int64_t elapsedMs,
                                           bool success) {
    for (auto& [s, stat] : stats_) {
        if (s != shape) continue;
        ++stat.count;
        if (success) ++stat.successes;
        stat.totalMs += elapsedMs;
        return;
    }
    CycleStat stat;
    stat.count = 1;
    stat.successes = success ? 1 : 0;
    stat.totalMs = elapsedMs;
    stats_.emplace_back(shape, stat);
}

std::string SelfOrganizingCognition::efficiency_report() const {
    std::ostringstream out;
    out << "eficiencia por tipo de problema:\n";
    for (const auto& [shape, stat] : stats_) {
        const double avg = stat.count ? static_cast<double>(stat.totalMs) /
                                            static_cast<double>(stat.count)
                                      : 0.0;
        const double rate = stat.count ? static_cast<double>(stat.successes) /
                                             static_cast<double>(stat.count)
                                       : 0.0;
        out << "  " << nexus::to_string(shape) << ": " << stat.count << " ciclos, "
            << static_cast<int>(avg) << "ms medio, " << static_cast<int>(rate * 100)
            << "% éxito\n";
    }
    if (stats_.empty()) out << "  (sin ciclos registrados)\n";
    return out.str();
}

}  // namespace nexus
