#include "reasoning_engine/reasoning_engine.hpp"

#include "infrastructure/log.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace nexus {

ReasoningEngine::ReasoningEngine(AtomStore& store, Config config)
    : store_(store),
      config_(std::move(config)),
      deductive_(store_, config_),
      inductive_(store_, config_),
      abductive_(store_, config_),
      analogical_(store_, config_),
      causal_(store_, config_),
      probabilistic_(store_, config_) {}

std::vector<Inference> ReasoningEngine::dedupe(std::vector<Inference> infs) {
    std::unordered_map<std::uint64_t, std::size_t> best;
    std::vector<Inference> out;
    for (auto& inf : infs) {
        const std::uint64_t key = inf.conclusion.value() * 131 +
                                  static_cast<std::uint64_t>(inf.relation);
        auto it = best.find(key);
        if (it == best.end()) {
            best[key] = out.size();
            out.push_back(std::move(inf));
            continue;
        }
        // Keep the strongest, but boost slightly when multiple modes agree.
        auto& existing = out[it->second];
        if (inf.confidence > existing.confidence) {
            const double boost = existing.confidence * 0.1;
            existing = std::move(inf);
            existing.confidence = std::min(0.99, existing.confidence + boost);
        } else {
            existing.confidence = std::min(0.99, existing.confidence + inf.confidence * 0.05);
        }
    }
    return out;
}

std::vector<Inference> ReasoningEngine::prune(const std::vector<Inference>& infs) const {
    const double floor = config_.get_double("reasoning.prune_threshold", 0.1);
    std::vector<Inference> out;
    for (const auto& inf : infs) {
        if (inf.confidence >= floor) out.push_back(inf);
    }
    return out;
}

ReasoningResult ReasoningEngine::reason(const std::vector<ConceptId>& premises) {
    ReasoningResult result;

    std::vector<Inference> all;

    for (auto premise : premises) {
        if (!premise.valid()) continue;

        // Deductive: classification chain.
        const auto chain = deductive_.classify(premise, 5);
        for (const auto& inf : chain.steps) all.push_back(inf);
        if (!chain.steps.empty()) result.chains.push_back(chain);

        // Causal: forward effects.
        for (const auto& path : causal_.effects_of(premise, 3, 4)) {
            if (path.nodes.size() < 2) continue;
            Inference inf;
            inf.mode = Inference::Mode::Causal;
            inf.rule = "causal_chain";
            inf.premises = {premise};
            inf.conclusion = path.nodes.back();
            inf.relation = RelationKind::Cause;
            inf.confidence = path.strength;
            inf.depth = path.nodes.size() - 1;
            inf.explanation = path.summary;
            all.push_back(std::move(inf));
        }

        // Abductive: explanations.
        for (const auto& inf : abductive_.explain(premise, 4)) all.push_back(inf);

        // Analogical: transferable knowledge.
        for (const auto& analogy : analogical_.find_analogies(premise, 3, 0.5)) {
            for (const auto& inf : analogical_.transfer(analogy.source, analogy.target)) {
                all.push_back(inf);
            }
        }

        // Probabilistic: belief propagation.
        const auto prop = probabilistic_.propagate(premise, 3);
        if (prop.confidence > 0.2) all.push_back(prop);
    }

    // Inductive pass over the whole store, only for entity premises.
    for (auto premise : premises) {
        const Concept* c = store_.find(premise);
        if (!c || c->kind() != ConceptKind::Entity) continue;
        for (const auto& inf : inductive_.generalize(premise, 2)) all.push_back(inf);
    }

    all = dedupe(std::move(all));
    all = prune(all);

    std::sort(all.begin(), all.end(),
              [](const Inference& a, const Inference& b) { return a.confidence > b.confidence; });

    const std::size_t cap = static_cast<std::size_t>(
        config_.get_int("reasoning.max_inferences", 512));
    if (all.size() > cap) all.resize(cap);

    result.contradictions = check_logic(all);
    result.consistent = result.contradictions.empty();

    // §10. Contradiction propagation. A conclusion that rests on an edge the
    // store already knows to be disputed must not be presented as solid as one
    // that rests on uncontested edges. Penalize the confidence of every
    // inference whose subject is involved in a contradiction, and record which
    // ones were touched so callers can mark the answer as hypothetical.
    {
        const std::vector<Contradiction> storeContradictions = store_.detect_contradictions();
        if (!storeContradictions.empty()) {
            std::unordered_set<std::uint64_t> disputedSubjects;
            for (const auto& c : storeContradictions) {
                if (c.type == Contradiction::Type::ConflictingProperty ||
                    c.type == Contradiction::Type::ConflictingRelation ||
                    c.type == Contradiction::Type::CyclicIsA ||
                    c.type == Contradiction::Type::MutuallyExclusiveCategories) {
                    disputedSubjects.insert(c.subject.value());
                }
            }
            if (!disputedSubjects.empty()) {
                for (auto& inf : all) {
                    bool disputed = false;
                    for (ConceptId p : inf.premises) {
                        if (disputedSubjects.count(p.value())) { disputed = true; break; }
                    }
                    if (!disputed && disputedSubjects.count(inf.conclusion.value())) {
                        disputed = true;
                    }
                    if (disputed) {
                        inf.confidence *= 0.5;
                        result.disputed = true;
                    }
                }
            }
        }
    }

    result.inferences = std::move(all);

    double sum = 0.0;
    for (const auto& inf : result.inferences) sum += inf.confidence;
    result.aggregateConfidence =
        result.inferences.empty()
            ? 0.0
            : sum / static_cast<double>(result.inferences.size());

    result.summary = "razonamiento: " + std::to_string(result.inferences.size()) +
                     " inferencias, confianza media " +
                     std::to_string(static_cast<int>(result.aggregateConfidence * 100)) + "%";
    log_info("reasoning_engine", result.summary);
    return result;
}

ReasoningResult ReasoningEngine::reason_with(Inference::Mode mode,
                                             const std::vector<ConceptId>& premises) {
    ReasoningResult result;
    std::vector<Inference> all;

    switch (mode) {
        case Inference::Mode::Deductive:
            for (auto p : premises) {
                const auto chain = deductive_.classify(p, 6);
                for (const auto& inf : chain.steps) all.push_back(inf);
                if (!chain.steps.empty()) result.chains.push_back(chain);
            }
            break;
        case Inference::Mode::Inductive:
            for (auto p : premises) {
                for (const auto& inf : inductive_.generalize(p, 2)) all.push_back(inf);
            }
            break;
        case Inference::Mode::Abductive:
            for (auto p : premises) {
                for (const auto& inf : abductive_.explain(p, 6)) all.push_back(inf);
            }
            break;
        case Inference::Mode::Analogical:
            for (auto p : premises) {
                for (const auto& a : analogical_.find_analogies(p, 4, 0.4)) {
                    for (const auto& inf : analogical_.transfer(a.source, a.target)) {
                        all.push_back(inf);
                    }
                }
            }
            break;
        case Inference::Mode::Causal:
            for (auto p : premises) {
                for (const auto& path : causal_.effects_of(p, 4, 6)) {
                    if (path.nodes.size() < 2) continue;
                    Inference inf;
                    inf.mode = Inference::Mode::Causal;
                    inf.rule = "causal_chain";
                    inf.premises = {p};
                    inf.conclusion = path.nodes.back();
                    inf.relation = RelationKind::Cause;
                    inf.confidence = path.strength;
                    inf.depth = path.nodes.size() - 1;
                    inf.explanation = path.summary;
                    all.push_back(std::move(inf));
                }
            }
            break;
        case Inference::Mode::Probabilistic:
            for (auto p : premises) {
                const auto prop = probabilistic_.propagate(p, 4);
                if (prop.confidence > 0.1) all.push_back(prop);
            }
            break;
    }

    all = dedupe(std::move(all));
    all = prune(all);
    std::sort(all.begin(), all.end(),
              [](const Inference& a, const Inference& b) { return a.confidence > b.confidence; });

    result.inferences = std::move(all);
    result.contradictions = check_logic(result.inferences);
    result.consistent = result.contradictions.empty();

    double sum = 0.0;
    for (const auto& inf : result.inferences) sum += inf.confidence;
    result.aggregateConfidence =
        result.inferences.empty() ? 0.0 : sum / static_cast<double>(result.inferences.size());
    result.summary = std::string("modo ") + Inference{mode, "", {}, ConceptId{}, RelationKind::Implies, 0.5, 0, ""}.mode_name() + ": " +
                     std::to_string(result.inferences.size()) + " inferencias";
    return result;
}

ReasoningResult ReasoningEngine::explain(ConceptId observation) {
    ReasoningResult result;

    // 1. Find candidate causes.
    const auto causes = abductive_.explain(observation, 5);
    for (const auto& inf : causes) result.inferences.push_back(inf);

    // 2. For each candidate cause, derive its consequences deductively.
    for (const auto& inf : causes) {
        const auto chain = deductive_.classify(inf.conclusion, 3);
        for (const auto& step : chain.steps) result.inferences.push_back(step);
        if (!chain.steps.empty()) result.chains.push_back(chain);
    }

    // 3. Check whether the observation is consistent with the causes.
    result.contradictions = check_logic(result.inferences);
    result.consistent = result.contradictions.empty();

    double sum = 0.0;
    for (const auto& inf : result.inferences) sum += inf.confidence;
    result.aggregateConfidence =
        result.inferences.empty() ? 0.0 : sum / static_cast<double>(result.inferences.size());

    const Concept* c = store_.find(observation);
    result.summary = "explicación de " + std::string(c ? c->name() : observation.str()) + ": " +
                     std::to_string(result.inferences.size()) + " inferencias";
    return result;
}

std::vector<Contradiction> ReasoningEngine::check_logic(
    const std::vector<Inference>& infs) const {
    std::vector<Contradiction> out;

    // Two inferences concluding the same concept with incompatible relations
    // (e.g. Cause vs Opposite) above threshold confidence is a red flag.
    for (std::size_t i = 0; i < infs.size(); ++i) {
        for (std::size_t j = i + 1; j < infs.size(); ++j) {
            if (infs[i].conclusion != infs[j].conclusion) continue;
            if (infs[i].relation == infs[j].relation) continue;
            if (infs[i].confidence < 0.5 || infs[j].confidence < 0.5) continue;

            const bool incompatible =
                (infs[i].relation == RelationKind::Opposite) !=
                (infs[j].relation == RelationKind::Opposite);
            if (!incompatible) continue;

            Contradiction c;
            c.type = Contradiction::Type::ConflictingRelation;
            c.subject = infs[i].conclusion;
            c.severity = std::min(infs[i].confidence, infs[j].confidence);
            c.description = "conclusiones incompatibles sobre " + infs[i].conclusion.str();
            out.push_back(std::move(c));
        }
    }

    // Cycles in causal conclusions.
    const auto cycles = causal_.detect_cycles();
    for (const auto& cycle : cycles) {
        Contradiction c;
        c.type = Contradiction::Type::ConflictingRelation;
        c.severity = 0.85;
        c.description = "ciclo causal detectado con " + std::to_string(cycle.size()) + " nodos";
        if (!cycle.empty()) c.subject = cycle.front();
        out.push_back(std::move(c));
    }

    return out;
}

}  // namespace nexus
