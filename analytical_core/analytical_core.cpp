#include "analytical_core/analytical_core.hpp"

#include "infrastructure/log.hpp"

#include <algorithm>
#include <sstream>

namespace nexus {

const char* Verdict::status_name() const noexcept {
    switch (status) {
        case Status::Accepted: return "accepted";
        case Status::Weakened: return "weakened";
        case Status::Rejected: return "rejected";
        case Status::Undecidable: return "undecidable";
    }
    return "unknown";
}

AnalyticalCore::AnalyticalCore(AtomStore& store, ReasoningEngine& reasoning, Config config)
    : store_(store), reasoning_(reasoning), config_(std::move(config)) {}

std::vector<Contradiction> AnalyticalCore::find_conflicts(const Intuition& intuition) const {
    std::vector<Contradiction> out;
    if (intuition.concepts.size() < 2) return out;

    const ConceptId a = intuition.concepts[0];
    const ConceptId b = intuition.concepts[1];

    // Direct opposition.
    for (auto rid : store_.edges_between(a, b)) {
        const Relation* r = store_.find(rid);
        if (r && r->kind() == RelationKind::Opposite) {
            Contradiction c;
            c.type = Contradiction::Type::ConflictingRelation;
            c.subject = a;
            c.object = b;
            c.severity = 0.9;
            c.description = "relación de oposición directa entre los conceptos";
            out.push_back(std::move(c));
        }
    }

    // Type mismatch: a property cannot be a kind of an entity.
    const Concept* ca = store_.find(a);
    const Concept* cb = store_.find(b);
    if (ca && cb) {
        if (intuition.kind == Intuition::Kind::Recognition &&
            ca->kind() != cb->kind()) {
            const bool compatible =
                (ca->kind() == ConceptKind::Property && cb->kind() == ConceptKind::State) ||
                (ca->kind() == ConceptKind::Action && cb->kind() == ConceptKind::Event);
            if (!compatible) {
                Contradiction c;
                c.type = Contradiction::Type::ConflictingRelation;
                c.subject = a;
                c.object = b;
                c.severity = 0.5;
                c.description = "tipos incompatibles: " + std::string(nexus::to_string(ca->kind())) +
                                " vs " + nexus::to_string(cb->kind());
                out.push_back(std::move(c));
            }
        }
    }

    return out;
}

double AnalyticalCore::evaluate_evidence(const std::vector<ConceptId>& claims) const {
    if (claims.empty()) return 0.0;
    double total = 0.0;
    for (auto id : claims) {
        const Concept* c = store_.find(id);
        if (!c) continue;
        // Evidence quality: confidence weighted by mass, saturating.
        const double mass = 1.0 - 1.0 / (1.0 + c->confidence().mass);
        total += c->confidence().value * (0.5 + 0.5 * mass);
    }
    return std::clamp(total / static_cast<double>(claims.size()), 0.0, 1.0);
}

Verdict AnalyticalCore::verify(const Intuition& intuition) {
    Verdict verdict;

    if (intuition.concepts.empty()) {
        verdict.status = Verdict::Status::Undecidable;
        verdict.justification = "la intuición no referencia ningún concepto";
        return verdict;
    }

    // 1. Contradiction check first: a contradicted hunch dies immediately.
    const auto conflicts = find_conflicts(intuition);
    for (const auto& c : conflicts) {
        if (c.severity >= 0.8) {
            verdict.status = Verdict::Status::Rejected;
            verdict.opposition = c.severity;
            verdict.justification = "refutada: " + c.description;
            log_debug("analytical_core", verdict.justification);
            return verdict;
        }
        verdict.opposition += c.severity * 0.5;
    }

    // 2. Positive support: does the graph back the connection?
    if (intuition.concepts.size() >= 2) {
        const ConceptId a = intuition.concepts[0];
        const ConceptId b = intuition.concepts[1];

        for (auto rid : store_.edges_between(a, b)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            verdict.support += r->confidence().value * r->weight();
        }

        // Deductive backing: shared superclass.
        const auto chainA = reasoning_.deductive().classify(a, 3);
        const auto chainB = reasoning_.deductive().classify(b, 3);
        for (const auto& sa : chainA.steps) {
            for (const auto& sb : chainB.steps) {
                if (sa.conclusion == sb.conclusion) {
                    verdict.support += 0.3 * std::min(sa.confidence, sb.confidence);
                    verdict.justification += "comparten superclase; ";
                }
            }
        }

        // Causal backing.
        const auto effects = reasoning_.causal().effects_of(a, 2, 4);
        for (const auto& path : effects) {
            if (path.nodes.back() == b) {
                verdict.support += path.strength * 0.8;
                verdict.justification += "existe camino causal; ";
            }
        }
    }

    verdict.support = std::clamp(verdict.support, 0.0, 1.0);
    verdict.opposition = std::clamp(verdict.opposition, 0.0, 1.0);

    const double net = verdict.support - verdict.opposition;
    if (net >= 0.4) {
        verdict.status = Verdict::Status::Accepted;
    } else if (net > 0.05) {
        verdict.status = Verdict::Status::Weakened;
    } else if (verdict.support < 0.05 && verdict.opposition < 0.05) {
        verdict.status = Verdict::Status::Undecidable;
        verdict.requiredKnowledge = intuition.concepts;
    } else {
        verdict.status = Verdict::Status::Rejected;
    }

    std::ostringstream why;
    why << "soporte " << static_cast<int>(verdict.support * 100) << "%, oposición "
        << static_cast<int>(verdict.opposition * 100) << "%";
    if (!verdict.justification.empty()) why << " — " << verdict.justification;
    verdict.justification = why.str();

    log_debug("analytical_core", "veredicto " + std::string(verdict.status_name()) + ": " +
                                     verdict.justification);
    return verdict;
}

std::vector<Verdict> AnalyticalCore::verify_all(const std::vector<Intuition>& intuitions) {
    std::vector<Verdict> out;
    out.reserve(intuitions.size());
    for (const auto& i : intuitions) out.push_back(verify(i));
    return out;
}

std::vector<std::string> AnalyticalCore::decompose(const std::vector<ConceptId>& problem) const {
    std::vector<std::string> parts;
    for (auto id : problem) {
        const Concept* c = store_.find(id);
        if (!c) continue;

        parts.push_back("¿qué es " + c->name() + "?");

        // Subproblems from its relations.
        for (auto rid : store_.out_edges(id)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            const Concept* target = store_.find(r->to());
            if (!target) continue;
            parts.push_back("¿qué relación " + std::string(nexus::to_string(r->kind())) +
                            " conecta " + c->name() + " con " + target->name() + "?");
        }
    }
    return parts;
}

std::string AnalyticalCore::correct(const Intuition& intuition,
                                    const Verdict& verdict) const {
    if (verdict.status == Verdict::Status::Accepted) {
        return "la intuición se sostiene; puede usarse";
    }
    if (verdict.status == Verdict::Status::Undecidable) {
        std::ostringstream out;
        out << "no puedo confirmarlo con lo que sé; necesitaría conocer: ";
        for (std::size_t i = 0; i < verdict.requiredKnowledge.size(); ++i) {
            const Concept* c = store_.find(verdict.requiredKnowledge[i]);
            if (i) out << ", ";
            out << (c ? c->name() : verdict.requiredKnowledge[i].str());
        }
        return out.str();
    }
    if (verdict.status == Verdict::Status::Rejected) {
        return "la intuición no se sostiene: " + verdict.justification;
    }
    return "la intuición es parcialmente correcta; conviene matizarla: " + verdict.justification;
}

AnalyticalCore::RootCause AnalyticalCore::root_cause(ConceptId symptom,
                                                     std::size_t maxDepth) const {
    RootCause rc;
    rc.symptom = symptom;
    rc.root = symptom;

    // Walk backwards along Cause edges, always following the strongest incoming
    // cause. Branches not taken are recorded so the trace shows what was ruled
    // out, not just what was chosen.
    ConceptId current = symptom;
    rc.chain.push_back(current);
    double weakest = 1.0;

    for (std::size_t depth = 0; depth < maxDepth; ++depth) {
        RelationId bestEdge;
        double bestConfidence = -1.0;
        std::vector<ConceptId> candidates;

        for (auto rid : store_.in_edges(current, RelationKind::Cause)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            candidates.push_back(r->from());
            if (r->confidence().value > bestConfidence) {
                bestConfidence = r->confidence().value;
                bestEdge = rid;
            }
        }

        if (candidates.empty()) break;  // reached a node with no cause: the root

        const Relation* chosen = store_.find(bestEdge);
        if (!chosen) break;

        // Record the branches we did not follow.
        for (auto candidate : candidates) {
            if (candidate != chosen->from()) rc.discarded.push_back(candidate);
        }

        weakest = std::min(weakest, bestConfidence);
        current = chosen->from();
        rc.chain.push_back(current);
    }

    rc.root = current;
    rc.confidence = std::clamp(weakest, 0.0, 1.0);

    auto name_of = [&](ConceptId id) -> std::string {
        const Concept* c = store_.find(id);
        return c ? c->name() : ("#" + std::to_string(id.value()));
    };

    std::ostringstream out;
    out << "causa raíz de " << name_of(symptom) << ": " << name_of(rc.root);
    out << " (cadena: ";
    for (std::size_t i = 0; i < rc.chain.size(); ++i) {
        if (i) out << " <- ";
        out << name_of(rc.chain[i]);
    }
    out << ")";
    if (!rc.discarded.empty()) {
        out << "; ramas descartadas: ";
        for (std::size_t i = 0; i < rc.discarded.size(); ++i) {
            if (i) out << ", ";
            out << name_of(rc.discarded[i]);
        }
    }
    rc.summary = out.str();

    log_info("analytical_core", rc.summary);
    return rc;
}

}  // namespace nexus
