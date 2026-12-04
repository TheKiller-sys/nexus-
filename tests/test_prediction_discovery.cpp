#include "test_harness.hpp"

#include "discovery_engine/discovery_engine.hpp"
#include "prediction_engine/prediction_engine.hpp"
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

NEXUS_TEST(prediction_engine_produces_scenarios) {
    AtomStore store;
    ReasoningEngine reasoning(store);
    PredictionEngine engine(store, reasoning);

    const ConceptId a = store.add(make_concept("a", ConceptKind::Event)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Event)).id();
    link(store, a, b, RelationKind::Cause);

    const auto prediction = engine.predict({a}, 3);
    CHECK(!prediction.scenarios.empty());
    CHECK_GT(prediction.probability, 0.0);
    CHECK_LT(prediction.probability, 1.0);
    CHECK(!prediction.statement.empty());
}

NEXUS_TEST(prediction_engine_handles_no_data) {
    AtomStore store;
    ReasoningEngine reasoning(store);
    PredictionEngine engine(store, reasoning);

    const auto prediction = engine.predict({}, 3);
    CHECK_NEAR(prediction.uncertainty, 1.0, 1e-9);
    CHECK(prediction.statement.find("sin información") != std::string::npos);
}

NEXUS_TEST(prediction_engine_compare) {
    AtomStore store;
    ReasoningEngine reasoning(store);
    PredictionEngine engine(store, reasoning);

    Prediction a;
    a.statement = "A";
    a.probability = 0.9;
    a.uncertainty = 0.1;

    Prediction b;
    b.statement = "B";
    b.probability = 0.3;
    b.uncertainty = 0.6;

    const auto verdict = engine.compare(a, b);
    CHECK(verdict.find("A está mejor soportada") != std::string::npos);
}

NEXUS_TEST(discovery_recombine_inherits_relations) {
    AtomStore store;
    ReasoningEngine reasoning(store);
    DiscoveryEngine engine(store, reasoning);

    Concept a = make_concept("coche", ConceptKind::Entity);
    a.add_feature("vehiculo", 1.0);
    const ConceptId coche = store.add(std::move(a)).id();

    Concept b = make_concept("barco", ConceptKind::Entity);
    b.add_feature("vehiculo", 0.9);
    const ConceptId barco = store.add(std::move(b)).id();

    const ConceptId ruedas = store.add(make_concept("ruedas", ConceptKind::Entity)).id();
    const ConceptId agua = store.add(make_concept("agua", ConceptKind::Entity)).id();
    link(store, coche, ruedas, RelationKind::HasA);
    link(store, barco, agua, RelationKind::HasA);

    const auto combo = engine.recombine(coche, barco);
    CHECK_EQ(combo.sources.size(), static_cast<std::size_t>(2));
    CHECK_GT(combo.inherited.size(), static_cast<std::size_t>(0));
    CHECK(!combo.label.empty());
    CHECK(combo.coherence > 0.0);
}

NEXUS_TEST(discovery_finds_patterns) {
    AtomStore store;
    ReasoningEngine reasoning(store);
    DiscoveryEngine engine(store, reasoning);

    const ConceptId prop = store.add(make_concept("rojo", ConceptKind::Property)).id();
    for (int i = 0; i < 4; ++i) {
        const ConceptId e = store.add(make_concept("e" + std::to_string(i),
                                                   ConceptKind::Entity)).id();
        link(store, e, prop, RelationKind::Property);
    }

    const auto patterns = engine.find_patterns(3, 5);
    CHECK(!patterns.empty());
    CHECK_GT(patterns.front().support, 2.0);
}

NEXUS_TEST(discovery_generates_hypotheses) {
    AtomStore store;
    ReasoningEngine reasoning(store);
    DiscoveryEngine engine(store, reasoning);

    const ConceptId prop = store.add(make_concept("rojo", ConceptKind::Property)).id();
    const ConceptId animal = store.add(make_concept("animal", ConceptKind::Entity)).id();
    for (int i = 0; i < 4; ++i) {
        const ConceptId e = store.add(make_concept("e" + std::to_string(i),
                                                   ConceptKind::Entity)).id();
        link(store, e, animal, RelationKind::IsA);
        link(store, e, prop, RelationKind::Property);
    }

    const auto hypotheses = engine.generate_hypotheses(5);
    CHECK(!hypotheses.empty());
    CHECK_GT(hypotheses.front().score(), 0.0);
}

NEXUS_TEST(discovery_novelty_of_unconnected_is_high) {
    AtomStore store;
    ReasoningEngine reasoning(store);
    DiscoveryEngine engine(store, reasoning);

    const ConceptId lone = store.add(make_concept("lone", ConceptKind::Entity)).id();
    CHECK_GT(engine.novelty_of(lone), 0.5);

    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    link(store, a, b, RelationKind::Associated);
    CHECK_LT(engine.novelty_of(a), engine.novelty_of(lone));
}

NEXUS_TEST(discovery_hidden_associations) {
    AtomStore store;
    ReasoningEngine reasoning(store);
    DiscoveryEngine engine(store, reasoning);

    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    const ConceptId c = store.add(make_concept("c", ConceptKind::Entity)).id();
    link(store, a, b, RelationKind::Associated);
    link(store, b, c, RelationKind::Associated);

    const auto hidden = engine.hidden_associations(10);
    CHECK(!hidden.empty());
    // a and c are two hops apart with no direct edge.
    bool found = false;
    for (const auto& h : hidden) {
        if ((h.sources[0] == a && h.sources[1] == c) ||
            (h.sources[0] == c && h.sources[1] == a)) {
            found = true;
        }
    }
    CHECK(found);
}
