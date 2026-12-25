#include "cognitive_synthesis/chain_audit.hpp"

#include "infrastructure/log.hpp"

#include <algorithm>
#include <sstream>
#include <unordered_set>

namespace nexus {

ChainAuditor::ChainAuditor(AtomStore& store) : store_(store) {}

bool ChainAuditor::step_is_grounded(const Inference& step) const {
    // A step is grounded when the store actually contains the relation it
    // claims, in the direction it claims. Inference steps that assert a
    // conclusion with no stored support are premises in disguise.
    for (auto rid : store_.edges_between(step.conclusion, step.premises.empty()
                                                                  ? step.conclusion
                                                                  : step.premises.front())) {
        const Relation* r = store_.find(rid);
        if (r && r->kind() == step.relation) return true;
    }
    for (auto premise : step.premises) {
        for (auto rid : store_.edges_between(premise, step.conclusion)) {
            const Relation* r = store_.find(rid);
            if (r && r->kind() == step.relation) return true;
        }
    }
    return false;
}

bool ChainAuditor::step_follows(const Inference& step) const {
    if (step.premises.empty()) return false;
    if (!step.conclusion.valid()) return false;

    // The conclusion must be reachable from at least one premise through a
    // stored relation of the kind the step claims — directly or transitively.
    std::unordered_set<std::uint64_t> visited;
    std::vector<ConceptId> frontier = step.premises;

    for (std::size_t depth = 0; depth < 6 && !frontier.empty(); ++depth) {
        std::vector<ConceptId> next;
        for (auto current : frontier) {
            if (!visited.insert(current.value()).second) continue;
            if (current == step.conclusion && depth > 0) return true;
            for (auto rid : store_.out_edges(current)) {
                const Relation* r = store_.find(rid);
                if (!r) continue;
                if (r->kind() != step.relation && r->kind() != RelationKind::Implies) continue;
                if (r->to() == step.conclusion) return true;
                next.push_back(r->to());
            }
        }
        frontier = std::move(next);
    }
    return false;
}

ChainAudit ChainAuditor::audit(const std::vector<Inference>& steps) const {
    ChainAudit audit;

    std::unordered_set<std::uint64_t> seen;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const Inference& step = steps[i];

        // Circularity: the same conclusion appears twice in the chain.
        if (!seen.insert(step.conclusion.value()).second) {
            audit.circular.push_back(step.conclusion);
            audit.weak_links.push_back(
                WeakLink{i, "conclusión repetida: la cadena se muerde la cola", 0.6});
            continue;
        }

        // Non-sequitur: the step claims a conclusion its premises do not reach.
        if (!step_follows(step)) {
            audit.weak_links.push_back(
                WeakLink{i, "no se sigue de las premisas con la regla declarada", 0.7});
        }

        // Unsupported premise: a step with no premises is an assertion, not an
        // inference. It can still be valid if the store grounds it.
        if (step.premises.empty() && !step_is_grounded(step)) {
            audit.unsupported_premises.push_back(step.conclusion);
            audit.weak_links.push_back(
                WeakLink{i, "premisa sin justificar en el almacén", 0.5});
        }
    }

    audit.valid = audit.weak_links.empty();

    // Penalty: each weak link multiplies the confidence by 0.5, floored so a
    // single bad link does not annihilate an otherwise strong chain.
    double penalty = 1.0;
    for (const auto& link : audit.weak_links) {
        penalty *= (1.0 - 0.5 * link.severity);
    }
    audit.penalty = std::clamp(penalty, 0.05, 1.0);

    std::ostringstream summary;
    if (audit.valid) {
        summary << "cadena válida (" << steps.size() << " pasos)";
    } else {
        summary << "cadena con " << audit.weak_links.size() << " eslabón(es) débil(es)";
        if (!audit.circular.empty()) summary << ", circular";
        if (!audit.unsupported_premises.empty()) summary << ", premisas sin justificar";
    }
    audit.summary = summary.str();

    log_debug("chain_audit", audit.summary);
    return audit;
}

ChainAudit ChainAuditor::audit(const ReasoningChain& chain) const {
    ChainAudit result = audit(chain.steps);
    if (chain.valid && !result.valid) {
        result.summary += " (la cadena se declaraba válida)";
    }
    return result;
}

double ChainAuditor::audited_confidence(const ReasoningChain& chain) const {
    const ChainAudit result = audit(chain);
    return std::clamp(chain.confidence * result.penalty, 0.0, 1.0);
}

}  // namespace nexus
