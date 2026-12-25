#include "reasoning_engine/generalization.hpp"

#include <algorithm>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace nexus {

const char* to_string(EpistemicStanding s) noexcept {
    switch (s) {
        case EpistemicStanding::Demonstrated: return "demostrado";
        case EpistemicStanding::Inferred: return "inferido";
        case EpistemicStanding::Hypothetical: return "hipotetico";
    }
    return "desconocido";
}

const char* Invariant::kind_name() const noexcept {
    switch (kind) {
        case Kind::SharedTarget: return "shared_target";
        case Kind::SharedSource: return "shared_source";
        case Kind::SharedRelation: return "shared_relation";
        case Kind::SharedProperty: return "shared_property";
    }
    return "unknown";
}

GeneralizationEngine::GeneralizationEngine(AtomStore& store, Config config)
    : store_(store), config_(std::move(config)) {}

// ---------------------------------------------------------------------------
// §3.1 Invariants
// ---------------------------------------------------------------------------

namespace {

const char* relation_word(RelationKind k) {
    switch (k) {
        case RelationKind::IsA: return "es";
        case RelationKind::Property: return "es";
        case RelationKind::Cause: return "causa";
        case RelationKind::Implies: return "implica";
        case RelationKind::HasA: return "tiene";
        case RelationKind::PartOf: return "es parte de";
        case RelationKind::Similar: return "se parece a";
        case RelationKind::Opposite: return "es opuesto a";
        default: return "se relaciona con";
    }
}

std::string concept_name(const AtomStore& store, ConceptId id) {
    const Concept* c = store.find(id);
    return c ? c->name() : "?";
}

}  // namespace

std::vector<Invariant> GeneralizationEngine::extract_invariants_of(
    RelationKind kind, std::size_t minSupport) const {
    std::vector<Invariant> out;

    // Shared target: many sources point to the same object under `kind`.
    std::unordered_map<std::uint64_t, std::vector<ConceptId>> byTarget;
    // Shared source: one source points to many objects under `kind`.
    std::unordered_map<std::uint64_t, std::vector<ConceptId>> bySource;
    // Shared relation label across different pairs.
    std::unordered_map<std::string, std::vector<std::pair<ConceptId, ConceptId>>> byLabel;

    for (auto rid : store_.all_relations()) {
        const Relation* r = store_.find(rid);
        if (!r || r->kind() != kind) continue;
        byTarget[r->to().value()].push_back(r->from());
        bySource[r->from().value()].push_back(r->to());
        if (!r->label().empty()) {
            byLabel[r->label()].push_back({r->from(), r->to()});
        }
    }

    for (const auto& [targetId, sources] : byTarget) {
        if (sources.size() < minSupport) continue;
        Invariant inv;
        inv.kind = Invariant::Kind::SharedTarget;
        inv.relation = kind;
        inv.anchor = ConceptId(targetId);
        inv.varying = sources;
        inv.support = sources.size();
        const std::string objName = concept_name(store_, ConceptId(targetId));
        inv.pattern = std::string("X ") + relation_word(kind) + " " + objName;
        std::ostringstream ex;
        ex << sources.size() << " conceptos comparten " << relation_word(kind) << " "
           << objName;
        inv.explanation = ex.str();
        const double shrink = static_cast<double>(sources.size()) /
                              (static_cast<double>(sources.size()) + 1.0);
        inv.confidence = std::clamp(0.5 + 0.45 * shrink, 0.0, 0.95);
        out.push_back(std::move(inv));
    }

    for (const auto& [sourceId, targets] : bySource) {
        if (targets.size() < minSupport) continue;
        Invariant inv;
        inv.kind = Invariant::Kind::SharedSource;
        inv.relation = kind;
        inv.anchor = ConceptId(sourceId);
        inv.varying = targets;
        inv.support = targets.size();
        const std::string srcName = concept_name(store_, ConceptId(sourceId));
        inv.pattern = std::string(srcName) + " " + relation_word(kind) + " Y";
        std::ostringstream ex;
        ex << srcName << " " << relation_word(kind) << " " << targets.size()
           << " conceptos distintos";
        inv.explanation = ex.str();
        const double shrink = static_cast<double>(targets.size()) /
                              (static_cast<double>(targets.size()) + 1.0);
        inv.confidence = std::clamp(0.5 + 0.45 * shrink, 0.0, 0.95);
        out.push_back(std::move(inv));
    }

    for (const auto& [label, pairs] : byLabel) {
        if (pairs.size() < minSupport) continue;
        Invariant inv;
        inv.kind = Invariant::Kind::SharedRelation;
        inv.relation = kind;
        inv.label = label;
        inv.support = pairs.size();
        for (const auto& [from, to] : pairs) {
            inv.varying.push_back(from);
            (void)to;
        }
        inv.pattern = std::string("X ") + label + " Y";
        std::ostringstream ex;
        ex << pairs.size() << " relaciones comparten la etiqueta '" << label << "'";
        inv.explanation = ex.str();
        const double shrink = static_cast<double>(pairs.size()) /
                              (static_cast<double>(pairs.size()) + 1.0);
        inv.confidence = std::clamp(0.45 + 0.45 * shrink, 0.0, 0.9);
        out.push_back(std::move(inv));
    }

    std::sort(out.begin(), out.end(),
              [](const Invariant& a, const Invariant& b) { return a.confidence > b.confidence; });
    return out;
}

std::vector<Invariant> GeneralizationEngine::extract_invariants(
    std::size_t minSupport, std::size_t maxResults) const {
    static constexpr RelationKind kKinds[] = {
        RelationKind::IsA,   RelationKind::Property, RelationKind::Cause,
        RelationKind::HasA,  RelationKind::PartOf,   RelationKind::Implies,
    };
    std::vector<Invariant> all;
    for (RelationKind k : kKinds) {
        auto found = extract_invariants_of(k, minSupport);
        for (auto& inv : found) all.push_back(std::move(inv));
    }

    // Shared feature keys across concepts: the connectionist counterpart of a
    // shared relation. A feature present in many concepts is an invariant of
    // the group even when no explicit relation was stored.
    std::unordered_map<std::string, std::vector<ConceptId>> byFeature;
    for (auto id : store_.all_concepts()) {
        const Concept* c = store_.find(id);
        if (!c) continue;
        for (const auto& f : c->features()) {
            byFeature[f.key].push_back(id);
        }
    }
    for (const auto& [key, ids] : byFeature) {
        if (ids.size() < minSupport) continue;
        Invariant inv;
        inv.kind = Invariant::Kind::SharedProperty;
        inv.relation = RelationKind::Property;
        inv.label = key;
        inv.varying = ids;
        inv.support = ids.size();
        inv.pattern = std::string("X tiene ") + key;
        std::ostringstream ex;
        ex << ids.size() << " conceptos comparten la caracteristica '" << key << "'";
        inv.explanation = ex.str();
        const double shrink = static_cast<double>(ids.size()) /
                              (static_cast<double>(ids.size()) + 1.0);
        inv.confidence = std::clamp(0.4 + 0.45 * shrink, 0.0, 0.9);
        all.push_back(std::move(inv));
    }

    std::sort(all.begin(), all.end(),
              [](const Invariant& a, const Invariant& b) { return a.confidence > b.confidence; });
    if (all.size() > maxResults) all.resize(maxResults);
    return all;
}

// ---------------------------------------------------------------------------
// §3.2 Abstraction ladder
// ---------------------------------------------------------------------------

std::vector<AbstractionLevel> GeneralizationEngine::abstraction_ladder(
    ConceptId subject, std::size_t maxDepth) const {
    std::vector<AbstractionLevel> ladder;
    const Concept* root = store_.find(subject);
    if (!root) return ladder;

    std::unordered_set<std::uint64_t> visited;
    ConceptId current = subject;
    std::size_t level = 0;
    while (level <= maxDepth && visited.insert(current.value()).second) {
        const Concept* c = store_.find(current);
        if (!c) break;
        AbstractionLevel lvl;
        lvl.node = current;
        lvl.name = c->name();
        lvl.level = level;
        lvl.confidence = c->confidence().value;
        ladder.push_back(std::move(lvl));

        // Step up: find the first is-a target.
        ConceptId next;
        for (auto rid : store_.out_edges(current, RelationKind::IsA)) {
            const Relation* r = store_.find(rid);
            if (r) { next = r->to(); break; }
        }
        if (!next.valid()) break;
        current = next;
        ++level;
    }
    return ladder;
}

std::optional<AbstractionLevel> GeneralizationEngine::most_general_ancestor(
    ConceptId subject, std::size_t maxDepth) const {
    auto ladder = abstraction_ladder(subject, maxDepth);
    if (ladder.size() <= 1) return std::nullopt;
    return ladder.back();
}

std::optional<AbstractionLevel> GeneralizationEngine::common_ancestor(
    ConceptId a, ConceptId b, std::size_t maxDepth) const {
    auto la = abstraction_ladder(a, maxDepth);
    auto lb = abstraction_ladder(b, maxDepth);
    if (la.empty() || lb.empty()) return std::nullopt;

    // Index b's ancestors by concept id with their level.
    std::unordered_map<std::uint64_t, const AbstractionLevel*> bIndex;
    for (const auto& lvl : lb) bIndex[lvl.node.value()] = &lvl;

    // The least common ancestor is the deepest shared node, i.e. the first one
    // found walking a's ladder from level 0 upward.
    for (const auto& lvl : la) {
        auto it = bIndex.find(lvl.node.value());
        if (it != bIndex.end()) {
            return lvl;
        }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// §3.3 Cross-domain transfer
// ---------------------------------------------------------------------------

TransferResult GeneralizationEngine::transfer(ConceptId source, ConceptId target) const {
    TransferResult tr;
    const Concept* src = store_.find(source);
    const Concept* tgt = store_.find(target);
    if (!src || !tgt) {
        tr.reason = "concepto origen o destino inexistente";
        return tr;
    }

    // The structural signature of a concept is the multiset of (relation kind,
    // target kind) edges leaving it. Two concepts are structurally compatible
    // when they share at least one relation kind with the same target kind.
    struct Sig {
        RelationKind rel;
        ConceptKind targetKind;
    };
    auto signature = [&](ConceptId id) {
        std::vector<Sig> sig;
        for (auto rid : store_.out_edges(id)) {
            const Relation* r = store_.find(rid);
            if (!r) continue;
            const Concept* to = store_.find(r->to());
            if (!to) continue;
            sig.push_back({r->kind(), to->kind()});
        }
        return sig;
    };

    auto srcSig = signature(source);
    auto tgtSig = signature(target);
    if (srcSig.empty() || tgtSig.empty()) {
        tr.reason = "uno de los conceptos no tiene estructura saliente";
        return tr;
    }

    std::size_t shared = 0;
    for (const auto& s : srcSig) {
        // Associated is the weakest link in the ontology: sharing it proves
        // nothing about structure. Counting it would let any two concepts
        // "transfer" to each other.
        if (s.rel == RelationKind::Associated) continue;
        for (const auto& t : tgtSig) {
            if (s.rel == t.rel && s.targetKind == t.targetKind) { ++shared; break; }
        }
    }
    // Compatibility requires that the shared shape cover at least half of the
    // smaller signature. One coincidental edge is not a structural match.
    const std::size_t smaller = std::min(srcSig.size(), tgtSig.size());
    if (shared == 0 || shared * 2 < smaller) {
        tr.reason = "las estructuras no son compatibles: la forma compartida (" +
                    std::to_string(shared) + ") no cubre la mitad de la firma mas pequena (" +
                    std::to_string(smaller) + ")";
        return tr;
    }

    tr.applied = true;
    tr.source_structure = std::string("concepto '") + src->name() + "' con " +
                          std::to_string(srcSig.size()) + " relaciones salientes";
    tr.fundamental_property = "comparten " + std::to_string(shared) +
                              " formas de relacion (tipo + clase de destino)";
    tr.equivalence = "el rol estructural de '" + src->name() + "' se corresponde con '" +
                     tgt->name() + "'";
    tr.differences = "los conceptos difieren en nombre y contenido; la equivalencia es "
                     "estructural, no semantica";
    tr.conditions = "la transferencia solo se aplica a las relaciones compartidas";
    tr.limitations = "no se transfieren propiedades especificas del dominio de origen";
    tr.outcome = "se pueden aplicar al destino los principios que dependan solo de las "
                 "relaciones compartidas";
    tr.confidence = std::clamp(static_cast<double>(shared) /
                                   static_cast<double>(std::max(srcSig.size(), tgtSig.size())),
                               0.0, 0.9);
    return tr;
}

std::vector<RelationId> GeneralizationEngine::materialize_transfer(ConceptId source,
                                                                  ConceptId target) {
    std::vector<RelationId> created;

    // The structural validation in transfer() is the gate. If it refuses, no
    // relation is created: a transfer that is not structurally justified must
    // not leak into the store.
    const TransferResult tr = transfer(source, target);
    if (!tr.applied) return created;

    const Concept* src = store_.find(source);
    const Concept* tgt = store_.find(target);
    if (!src || !tgt) return created;

    // Copy only the relations that make up the shared shape: same relation kind
    // and same target kind. Associated is excluded for the same reason transfer()
    // excludes it: sharing it proves nothing structural.
    for (auto rid : store_.out_edges(source)) {
        const Relation* r = store_.find(rid);
        if (!r) continue;
        if (r->kind() == RelationKind::Associated) continue;
        const Concept* to = store_.find(r->to());
        if (!to) continue;

        // Does the target already have this exact edge? Do not duplicate.
        bool exists = false;
        for (auto trid : store_.out_edges(target)) {
            const Relation* existing = store_.find(trid);
            if (existing && existing->kind() == r->kind() && existing->to() == r->to()) {
                exists = true;
                break;
            }
        }
        if (exists) continue;

        Relation copy = Relation::create(
            target, r->to(), r->kind(),
            Provenance::inference("generalization:transfer from '" + src->name() + "'"));
        copy.set_label(r->label());
        // Reduced confidence: the relation holds for the target by structural
        // analogy, not by direct observation.
        copy.confidence() = Confidence::from_evidence(tr.confidence * 3.0,
                                                      (1.0 - tr.confidence) * 2.0);
        Relation& stored = store_.add(std::move(copy));
        created.push_back(stored.id());
    }
    return created;
}

// ---------------------------------------------------------------------------
// §3.4 Principle induction and validation
// ---------------------------------------------------------------------------

InducedPrinciple GeneralizationEngine::induce_and_validate(
    const std::vector<ObservedCase>& cases) const {
    InductiveReasoner inductive(store_, config_);
    InducedPrinciple p = inductive.induce_principle(cases);
    if (!p.valid) return p;

    // Validation: check whether any case subject already contradicts the
    // principle by having a different object under the same relation.
    std::size_t contradictions = 0;
    for (auto subject : p.instances) {
        for (auto rid : store_.out_edges(subject, p.relation)) {
            const Relation* r = store_.find(rid);
            if (r && r->to() != p.invariant_object) { ++contradictions; break; }
        }
    }
    if (contradictions > 0) {
        p.confidence = std::clamp(p.confidence * (1.0 - 0.2 * static_cast<double>(contradictions)),
                                  0.0, 0.95);
    }
    return p;
}

PrincipleValidation GeneralizationEngine::validate_application(
    const InducedPrinciple& principle, ConceptId subject) const {
    PrincipleValidation v;
    if (!principle.valid) {
        v.refuted = true;
        v.revision_history.push_back("principio invalido: no se puede aplicar");
        return v;
    }

    v.supporting_cases = principle.instances;
    v.domain_of_validity = principle.pattern;
    v.application_conditions = "el sujeto debe ser un concepto del mismo tipo que las instancias";
    v.confidence = principle.confidence;

    // A counterexample is a subject that has an explicit different object under
    // the same relation. If found, the principle does not apply to it.
    for (auto rid : store_.out_edges(subject, principle.relation)) {
        const Relation* r = store_.find(rid);
        if (r && r->to() != principle.invariant_object) {
            v.counterexamples.push_back(subject);
            v.refuted = true;
            v.standing = EpistemicStanding::Hypothetical;
            v.confidence = std::clamp(v.confidence * 0.5, 0.0, 0.5);
            v.revision_history.push_back("contraejemplo explicito encontrado para el sujeto");
            return v;
        }
    }

    // The subject already satisfies the principle: demonstrated.
    for (auto rid : store_.out_edges(subject, principle.relation)) {
        const Relation* r = store_.find(rid);
        if (r && r->to() == principle.invariant_object) {
            v.standing = EpistemicStanding::Demonstrated;
            return v;
        }
    }

    // No conflict, no confirmation: the principle predicts, it does not assert.
    v.standing = EpistemicStanding::Inferred;
    return v;
}

void GeneralizationEngine::refute_principle(
    InducedPrinciple& principle, const std::vector<ConceptId>& counterexamples) const {
    if (counterexamples.empty()) return;
    // Each counterexample erodes confidence; enough of them flip the principle
    // to invalid. This is the "eliminación de principios refutados" the plan
    // asks for, expressed as a threshold rather than a hard delete so the
    // revision stays auditable.
    const double erosion = 1.0 / (static_cast<double>(counterexamples.size()) + 2.0);
    principle.confidence = std::clamp(principle.confidence * (1.0 - erosion), 0.0, 0.95);
    if (counterexamples.size() >= principle.support) {
        principle.valid = false;
        principle.explanation += " | refutado por " +
                                 std::to_string(counterexamples.size()) + " contraejemplos";
    } else {
        principle.explanation += " | debilitado por " +
                                 std::to_string(counterexamples.size()) + " contraejemplos";
    }
}

EpistemicStanding GeneralizationEngine::standing_of(const Inference& inf) {
    if (inf.mode == Inference::Mode::Deductive) return EpistemicStanding::Demonstrated;
    if (inf.confidence >= 0.75) return EpistemicStanding::Inferred;
    return EpistemicStanding::Hypothetical;
}

}  // namespace nexus
