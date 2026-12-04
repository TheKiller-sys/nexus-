#include "test_harness.hpp"

#include "cognitive_evolution/evolution.hpp"
#include "cognitive_synthesis/synthesis.hpp"
#include "memory_engine/memory_engine.hpp"
#include "reasoning_engine/reasoning_engine.hpp"
#include "self_organizing_cognition/self_organizing.hpp"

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

struct Fixture {
    AtomStore store;
    MemoryEngine memory{store};
    ReasoningEngine reasoning{store};
    IntuitiveCore intuitive{store, memory.associative(), memory.semantic()};
    AnalyticalCore analytical{store, reasoning};
    DecisionEngine decision{store};
    CognitiveSynthesis synthesis{store, memory, reasoning, intuitive, analytical, decision};
};

}  // namespace

NEXUS_TEST(evolution_acquire_reinforces_confidence) {
    AtomStore store;
    MemoryEngine memory(store);
    CognitiveEvolution evolution(store, memory);

    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const double before = store.find(a)->confidence().value;
    evolution.acquire({a}, 0.9, "test");
    CHECK_GT(store.find(a)->confidence().value, before);
    CHECK_EQ(evolution.history().size(), static_cast<std::size_t>(1));
}

NEXUS_TEST(evolution_revise_penalizes_error_more) {
    AtomStore store;
    MemoryEngine memory(store);
    CognitiveEvolution evolution(store, memory);

    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const double start = store.find(a)->confidence().value;

    evolution.revise(a, false, 0.8);
    const double afterError = store.find(a)->confidence().value;
    CHECK_LT(afterError, start);
    CHECK_EQ(evolution.revision_count(), static_cast<std::size_t>(1));

    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    evolution.revise(b, true, 0.8);
    // A correct prediction raises confidence less than an error lowers it.
    const double gain = store.find(b)->confidence().value - 0.8;
    const double loss = start - afterError;
    CHECK_GT(loss, gain);
}

NEXUS_TEST(evolution_records_strategies) {
    AtomStore store;
    MemoryEngine memory(store);
    CognitiveEvolution evolution(store, memory);

    evolution.record_strategy("causal", Inference::Mode::Causal, true);
    evolution.record_strategy("causal", Inference::Mode::Causal, true);
    evolution.record_strategy("causal", Inference::Mode::Deductive, false);

    CHECK(evolution.best_strategy("causal") == Inference::Mode::Causal);
    // Unknown shape falls back to a heuristic.
    CHECK(evolution.best_strategy("explanation") == Inference::Mode::Abductive);
}

NEXUS_TEST(evolution_evolve_runs_clean) {
    AtomStore store;
    MemoryEngine memory(store);
    CognitiveEvolution evolution(store, memory);

    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    link(store, a, b, RelationKind::IsA);

    evolution.evolve();
    CHECK_GT(evolution.average_confidence(), 0.0);
}

NEXUS_TEST(organizing_classifies_by_text) {
    Fixture f;
    SelfOrganizingCognition organizing(f.store, f.synthesis);

    const ConceptId a = f.store.add(make_concept("a", ConceptKind::Entity)).id();
    CHECK(organizing.classify({a}, "¿por qué ocurre esto?") == ProblemShape::Explanation);
    CHECK(organizing.classify({a}, "¿qué pasará mañana?") == ProblemShape::Prediction);
    CHECK(organizing.classify({a}, "¿qué es un perro?") == ProblemShape::Definition);
    CHECK(organizing.classify({a}, "verifica si es cierto") == ProblemShape::Verification);
    CHECK(organizing.classify({a}, "¿qué diferencia hay?") == ProblemShape::Comparison);
}

NEXUS_TEST(organizing_plans_routes) {
    Fixture f;
    SelfOrganizingCognition organizing(f.store, f.synthesis);

    const auto verification = organizing.plan(ProblemShape::Verification);
    CHECK(!verification.useIntuitive);
    CHECK(verification.useAnalytical);
    CHECK(!verification.modes.empty());

    const auto discovery = organizing.plan(ProblemShape::Discovery);
    CHECK(discovery.useDiscovery);
    CHECK_GT(discovery.budgetMs, verification.budgetMs);
}

NEXUS_TEST(organizing_solve_runs_and_records) {
    Fixture f;
    SelfOrganizingCognition organizing(f.store, f.synthesis);

    const ConceptId perro = f.store.add(make_concept("perro", ConceptKind::Entity)).id();
    const ConceptId animal = f.store.add(make_concept("animal", ConceptKind::Entity)).id();
    link(f.store, perro, animal, RelationKind::IsA);

    ExecutionContext ctx;
    const auto thought = organizing.solve({perro}, "¿qué es un perro?", ctx);
    CHECK(!thought.content.empty());

    const auto report = organizing.efficiency_report();
    CHECK(report.find("definition") != std::string::npos ||
          report.find("ciclos") != std::string::npos);
}

NEXUS_TEST(organizing_reorganize_widens_route) {
    Fixture f;
    SelfOrganizingCognition organizing(f.store, f.synthesis);

    const ConceptId a = f.store.add(make_concept("a", ConceptKind::Entity)).id();
    const auto route = organizing.plan(ProblemShape::Definition);
    Thought previous;
    previous.concepts = {a};

    ExecutionContext ctx;
    const auto retried = organizing.reorganize(route, previous, ctx);
    CHECK(!retried.notes.empty());
    CHECK(retried.notes.back().find("reorganización") != std::string::npos);
}
