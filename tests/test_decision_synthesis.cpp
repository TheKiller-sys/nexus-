#include "test_harness.hpp"

#include "analytical_core/analytical_core.hpp"
#include "cognitive_synthesis/synthesis.hpp"
#include "decision_engine/decision_engine.hpp"
#include "intuitive_core/intuitive_core.hpp"
#include "memory_engine/memory_engine.hpp"
#include "reasoning_engine/reasoning_engine.hpp"

using namespace nexus;

namespace {

Concept make_concept(const std::string& name, ConceptKind kind) {
    Concept c = Concept::create(name, kind, Provenance::user("test"));
    c.set_canonical(canonicalize(name));
    c.confidence().value = 0.8;
    c.confidence().mass = 3.0;
    return c;
}

RelationId link(AtomStore& store, ConceptId a, ConceptId b, RelationKind kind,
               double confidence = 0.9) {
    Relation r = Relation::create(a, b, kind, Provenance::user("test"));
    r.confidence() = Confidence::from_evidence(confidence * 5.0, 0.5);
    return store.add(std::move(r)).id();
}

}  // namespace

NEXUS_TEST(decision_engine_selects_best_alternative) {
    AtomStore store;
    DecisionEngine engine(store);

    Alternative good;
    good.label = "buena";
    good.supporting = {ConceptId(1), ConceptId(2), ConceptId(3)};
    good.expectedValue = 0.9;
    good.risk = 0.1;

    Alternative bad;
    bad.label = "mala";
    bad.supporting = {ConceptId(4)};
    bad.opposing = {ConceptId(5), ConceptId(6)};
    bad.expectedValue = 0.2;
    bad.risk = 0.8;

    const auto decision = engine.decide({good, bad});
    CHECK_EQ(decision.chosen.label, std::string("buena"));
    CHECK_GT(decision.confidence, 0.0);
    CHECK(!decision.rationale.empty());
}

NEXUS_TEST(decision_engine_flags_fragile_choice) {
    AtomStore store;
    DecisionEngine engine(store);

    Alternative a;
    a.label = "a";
    a.expectedValue = 0.5;
    a.risk = 0.5;

    Alternative b;
    b.label = "b";
    b.expectedValue = 0.5;
    b.risk = 0.5;

    const auto decision = engine.decide({a, b});
    CHECK(decision.needs_review);
    CHECK(!decision.caveats.empty());
}

NEXUS_TEST(decision_engine_empty_is_review) {
    AtomStore store;
    DecisionEngine engine(store);
    const auto decision = engine.decide({});
    CHECK(decision.needs_review);
    CHECK_EQ(decision.confidence, 0.0);
}

NEXUS_TEST(decision_engine_from_hypothesis) {
    AtomStore store;
    DecisionEngine engine(store);

    Hypothesis h = Hypothesis::create("test", Provenance::synthesis("test"));
    const HypothesisId id = store.add(std::move(h)).id();

    Evidence e = Evidence::create("apoyo", Evidence::Polarity::Supports,
                                  Evidence::Kind::Observation, 0.9, Provenance::user("test"));
    const EvidenceId eid = store.add(std::move(e)).id();
    store.find(id)->add_evidence(eid);

    const auto alt = engine.from_hypothesis(id);
    CHECK_EQ(alt.label, std::string("test"));
    CHECK_GT(alt.expectedValue, 0.0);
}

NEXUS_TEST(intuitive_core_recognizes_similar) {
    AtomStore store;
    MemoryEngine memory(store);
    ReasoningEngine reasoning(store);
    IntuitiveCore intuitive(store, memory.associative(), memory.semantic());

    Concept a = make_concept("perro", ConceptKind::Entity);
    a.add_feature("animal", 1.0);
    a.add_feature("mascota", 1.0);
    const ConceptId perro = store.add(std::move(a)).id();

    Concept b = make_concept("gato", ConceptKind::Entity);
    b.add_feature("animal", 1.0);
    b.add_feature("mascota", 0.9);
    const ConceptId gato = store.add(std::move(b)).id();

    const auto intuitions = intuitive.recognize({perro}, 5);
    CHECK(!intuitions.empty());
    CHECK_EQ(intuitions.front().concepts[1], gato);
    CHECK(intuitions.front().confidence <= 0.6);
}

NEXUS_TEST(intuitive_core_associates) {
    AtomStore store;
    MemoryEngine memory(store);
    IntuitiveCore intuitive(store, memory.associative(), memory.semantic());

    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    memory.associative().associate(a, b, 1.0);

    const auto intuitions = intuitive.associate({a}, 5);
    CHECK(!intuitions.empty());
    CHECK_EQ(intuitions.front().concepts[1], b);
}

NEXUS_TEST(analytical_core_accepts_supported) {
    AtomStore store;
    ReasoningEngine reasoning(store);
    AnalyticalCore analytical(store, reasoning);

    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    link(store, a, b, RelationKind::IsA, 0.95);

    Intuition intuition;
    intuition.kind = Intuition::Kind::Recognition;
    intuition.concepts = {a, b};
    intuition.strength = 0.9;

    const auto verdict = analytical.verify(intuition);
    CHECK(verdict.status == Verdict::Status::Accepted);
    CHECK_GT(verdict.support, verdict.opposition);
}

NEXUS_TEST(analytical_core_rejects_opposites) {
    AtomStore store;
    ReasoningEngine reasoning(store);
    AnalyticalCore analytical(store, reasoning);

    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    link(store, a, b, RelationKind::Opposite, 0.95);

    Intuition intuition;
    intuition.kind = Intuition::Kind::Recognition;
    intuition.concepts = {a, b};
    intuition.strength = 0.9;

    const auto verdict = analytical.verify(intuition);
    CHECK(verdict.status == Verdict::Status::Rejected);
}

NEXUS_TEST(analytical_core_undecidable_without_knowledge) {
    AtomStore store;
    ReasoningEngine reasoning(store);
    AnalyticalCore analytical(store, reasoning);

    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();

    Intuition intuition;
    intuition.kind = Intuition::Kind::Association;
    intuition.concepts = {a, b};

    const auto verdict = analytical.verify(intuition);
    CHECK(verdict.status == Verdict::Status::Undecidable);
    CHECK(!verdict.requiredKnowledge.empty());
}

NEXUS_TEST(synthesis_runs_full_cycle) {
    AtomStore store;
    MemoryEngine memory(store);
    ReasoningEngine reasoning(store);
    IntuitiveCore intuitive(store, memory.associative(), memory.semantic());
    AnalyticalCore analytical(store, reasoning);
    DecisionEngine decision(store);
    CognitiveSynthesis synthesis(store, memory, reasoning, intuitive, analytical, decision);

    const ConceptId perro = store.add(make_concept("perro", ConceptKind::Entity)).id();
    const ConceptId animal = store.add(make_concept("animal", ConceptKind::Entity)).id();
    link(store, perro, animal, RelationKind::IsA);

    ExecutionContext ctx;
    const auto thought = synthesis.think({perro}, ctx);
    CHECK(!thought.content.empty());
    CHECK_GT(thought.confidence, 0.0);
    CHECK_EQ(synthesis.state(), CognitiveState::Idle);
    CHECK_EQ(synthesis.cycles(), static_cast<std::uint64_t>(1));
}

NEXUS_TEST(synthesis_integrate_combines_thoughts) {
    AtomStore store;
    MemoryEngine memory(store);
    ReasoningEngine reasoning(store);
    IntuitiveCore intuitive(store, memory.associative(), memory.semantic());
    AnalyticalCore analytical(store, reasoning);
    DecisionEngine decision(store);
    CognitiveSynthesis synthesis(store, memory, reasoning, intuitive, analytical, decision);

    Thought t1;
    t1.confidence = 0.8;
    t1.uncertainty = 0.2;
    Inference inf;
    inf.confidence = 0.8;
    t1.inferences.push_back(inf);

    Thought t2 = t1;
    t2.confidence = 0.6;

    const auto integrated = synthesis.integrate({t1, t2});
    CHECK(!integrated.inferences.empty());
    CHECK_GT(integrated.confidence, 0.0);
}
