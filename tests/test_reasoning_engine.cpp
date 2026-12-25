#include "test_harness.hpp"

#include "reasoning_engine/abductive.hpp"
#include "reasoning_engine/analogical.hpp"
#include "reasoning_engine/causal.hpp"
#include "reasoning_engine/deductive.hpp"
#include "reasoning_engine/inductive.hpp"
#include "reasoning_engine/probabilistic.hpp"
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

NEXUS_TEST(deductive_classify_follows_is_a_chain) {
    AtomStore store;
    const ConceptId perro = store.add(make_concept("perro", ConceptKind::Entity)).id();
    const ConceptId animal = store.add(make_concept("animal", ConceptKind::Entity)).id();
    const ConceptId serVivo = store.add(make_concept("ser vivo", ConceptKind::Entity)).id();

    link(store, perro, animal, RelationKind::IsA);
    link(store, animal, serVivo, RelationKind::IsA);

    DeductiveReasoner reasoner(store);
    const auto chain = reasoner.classify(perro, 5);
    CHECK_EQ(chain.steps.size(), static_cast<std::size_t>(2));
    CHECK(chain.valid);
    CHECK_GT(chain.confidence, 0.5);
}

NEXUS_TEST(deductive_entails_is_a_transitively) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    const ConceptId c = store.add(make_concept("c", ConceptKind::Entity)).id();

    link(store, a, b, RelationKind::IsA);
    link(store, b, c, RelationKind::IsA);

    DeductiveReasoner reasoner(store);
    const auto chain = reasoner.entails_is_a(a, c, 5);
    CHECK(chain.has_value());
    CHECK_EQ(chain->steps.size(), static_cast<std::size_t>(2));

    const auto missing = reasoner.entails_is_a(c, a, 5);
    CHECK(!missing.has_value());
}

NEXUS_TEST(deductive_identity_entails_itself) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    DeductiveReasoner reasoner(store);
    const auto chain = reasoner.entails_is_a(a, a, 3);
    CHECK(chain.has_value());
    CHECK_NEAR(chain->confidence, 1.0, 1e-9);
}

NEXUS_TEST(deductive_modus_ponens_chain) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    const ConceptId c = store.add(make_concept("c", ConceptKind::Entity)).id();

    link(store, a, b, RelationKind::Implies);
    link(store, b, c, RelationKind::Implies);

    DeductiveReasoner reasoner(store);
    const auto chain = reasoner.modus_ponens(a, 5);
    CHECK(chain.has_value());
    CHECK_EQ(chain->steps.size(), static_cast<std::size_t>(2));
}

NEXUS_TEST(inductive_generalizes_shared_property) {
    AtomStore store;
    const ConceptId animal = store.add(make_concept("animal", ConceptKind::Entity)).id();
    const ConceptId rojo = store.add(make_concept("rojo", ConceptKind::Property)).id();

    const ConceptId a1 = store.add(make_concept("a1", ConceptKind::Entity)).id();
    const ConceptId a2 = store.add(make_concept("a2", ConceptKind::Entity)).id();
    const ConceptId a3 = store.add(make_concept("a3", ConceptKind::Entity)).id();

    link(store, a1, animal, RelationKind::IsA);
    link(store, a2, animal, RelationKind::IsA);
    link(store, a3, animal, RelationKind::IsA);

    link(store, a1, rojo, RelationKind::Property);
    link(store, a2, rojo, RelationKind::Property);
    link(store, a3, rojo, RelationKind::Property);

    InductiveReasoner reasoner(store);
    const auto generalizations = reasoner.generalize(animal, 2);
    CHECK(!generalizations.empty());
    CHECK_EQ(generalizations.front().conclusion, rojo);
    CHECK_GT(generalizations.front().confidence, 0.5);
}

NEXUS_TEST(inductive_probability_is_smoothed) {
    AtomStore store;
    const ConceptId cls = store.add(make_concept("cls", ConceptKind::Entity)).id();
    const ConceptId prop = store.add(make_concept("prop", ConceptKind::Property)).id();
    const ConceptId inst = store.add(make_concept("inst", ConceptKind::Entity)).id();
    link(store, inst, cls, RelationKind::IsA);
    link(store, inst, prop, RelationKind::Property);

    InductiveReasoner reasoner(store);
    std::size_t support = 0;
    std::size_t total = 0;
    const double p = reasoner.estimate_property_probability(cls, prop, support, total);
    CHECK_EQ(support, static_cast<std::size_t>(1));
    CHECK_EQ(total, static_cast<std::size_t>(1));
    CHECK_LT(p, 1.0);
    CHECK_GT(p, 0.5);
}

NEXUS_TEST(abductive_finds_direct_cause) {
    AtomStore store;
    const ConceptId lluvia = store.add(make_concept("lluvia", ConceptKind::Event)).id();
    const ConceptId suelo = store.add(make_concept("suelo mojado", ConceptKind::State)).id();
    link(store, lluvia, suelo, RelationKind::Cause, 0.95);

    AbductiveReasoner reasoner(store);
    const auto explanations = reasoner.explain(suelo, 5);
    CHECK(!explanations.empty());
    CHECK_EQ(explanations.front().conclusion, lluvia);
    CHECK_GT(explanations.front().confidence, 0.5);
}

NEXUS_TEST(abductive_best_explanation_covers_observations) {
    AtomStore store;
    const ConceptId causa = store.add(make_concept("causa", ConceptKind::Event)).id();
    const ConceptId o1 = store.add(make_concept("o1", ConceptKind::State)).id();
    const ConceptId o2 = store.add(make_concept("o2", ConceptKind::State)).id();
    link(store, causa, o1, RelationKind::Cause);
    link(store, causa, o2, RelationKind::Cause);

    AbductiveReasoner reasoner(store);
    const auto best = reasoner.best_explanation({o1, o2}, 3);
    CHECK(!best.empty());
    CHECK_EQ(best.front().conclusion, causa);
}

NEXUS_TEST(analogical_finds_similar_structure) {
    AtomStore store;
    Concept a = make_concept("perro", ConceptKind::Entity);
    a.add_feature("animal", 1.0);
    a.add_feature("mascota", 1.0);
    const ConceptId perro = store.add(std::move(a)).id();

    Concept b = make_concept("gato", ConceptKind::Entity);
    b.add_feature("animal", 1.0);
    b.add_feature("mascota", 0.9);
    const ConceptId gato = store.add(std::move(b)).id();

    const ConceptId animal = store.add(make_concept("animal", ConceptKind::Entity)).id();
    link(store, perro, animal, RelationKind::IsA);

    AnalogicalReasoner reasoner(store);
    const auto analogies = reasoner.find_analogies(perro, 5, 0.3);
    CHECK(!analogies.empty());

    const auto transfers = reasoner.transfer(perro, gato);
    // IsA is not transferred by design.
    for (const auto& t : transfers) {
        CHECK(t.relation != RelationKind::IsA);
    }
}

NEXUS_TEST(analogical_solve_proportional) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    const ConceptId c = store.add(make_concept("c", ConceptKind::Entity)).id();
    const ConceptId d = store.add(make_concept("d", ConceptKind::Entity)).id();

    link(store, a, b, RelationKind::Similar);
    link(store, c, d, RelationKind::Similar);

    AnalogicalReasoner reasoner(store);
    const auto solutions = reasoner.solve_analogy(a, b, c, 5);
    CHECK(!solutions.empty());
    CHECK_EQ(solutions.front().conclusion, d);
}

NEXUS_TEST(causal_effects_and_causes) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Event)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Event)).id();
    const ConceptId c = store.add(make_concept("c", ConceptKind::Event)).id();

    link(store, a, b, RelationKind::Cause);
    link(store, b, c, RelationKind::Cause);

    CausalReasoner reasoner(store);
    const auto effects = reasoner.effects_of(a, 4, 10);
    CHECK_EQ(effects.size(), static_cast<std::size_t>(2));

    const auto causes = reasoner.causes_of(c, 4, 10);
    CHECK_EQ(causes.size(), static_cast<std::size_t>(2));
}

NEXUS_TEST(causal_detects_cycle) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Event)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Event)).id();
    link(store, a, b, RelationKind::Cause);
    link(store, b, a, RelationKind::Cause);

    CausalReasoner reasoner(store);
    const auto cycles = reasoner.detect_cycles();
    CHECK(!cycles.empty());
}

NEXUS_TEST(causal_downstream) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Event)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Event)).id();
    link(store, a, b, RelationKind::Cause);

    CausalReasoner reasoner(store);
    const auto downstream = reasoner.downstream_of(a, 3);
    CHECK_EQ(downstream.size(), static_cast<std::size_t>(1));
    CHECK_EQ(downstream.front(), b);
}

NEXUS_TEST(probabilistic_posterior_is_bounded) {
    AtomStore store;
    const ConceptId h = store.add(make_concept("h", ConceptKind::Entity)).id();
    const ConceptId e = store.add(make_concept("e", ConceptKind::Entity)).id();
    link(store, h, e, RelationKind::Implies, 0.9);

    ProbabilisticReasoner reasoner(store);
    const double p = reasoner.posterior(h, e);
    CHECK_GT(p, 0.0);
    CHECK_LT(p, 1.0);
    CHECK_GT(p, 0.5);
}

NEXUS_TEST(probabilistic_combine_evidence_increases_belief) {
    AtomStore store;
    const ConceptId h = store.add(make_concept("h", ConceptKind::Entity)).id();
    const ConceptId e1 = store.add(make_concept("e1", ConceptKind::Entity)).id();
    const ConceptId e2 = store.add(make_concept("e2", ConceptKind::Entity)).id();
    link(store, h, e1, RelationKind::Implies, 0.8);
    link(store, h, e2, RelationKind::Implies, 0.8);

    ProbabilisticReasoner reasoner(store);
    const double single = reasoner.combine_evidence(h, {e1});
    const double both = reasoner.combine_evidence(h, {e1, e2});
    CHECK_GT(both, single);
    CHECK_LT(both, 1.0);
}

NEXUS_TEST(reasoning_engine_merges_and_prunes) {
    AtomStore store;
    const ConceptId perro = store.add(make_concept("perro", ConceptKind::Entity)).id();
    const ConceptId animal = store.add(make_concept("animal", ConceptKind::Entity)).id();
    link(store, perro, animal, RelationKind::IsA);

    ReasoningEngine engine(store);
    const auto result = engine.reason({perro});
    CHECK(!result.inferences.empty());
    CHECK_GT(result.aggregateConfidence, 0.0);
    CHECK(!result.summary.empty());
}

NEXUS_TEST(reasoning_engine_reason_with_single_mode) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    link(store, a, b, RelationKind::IsA);

    ReasoningEngine engine(store);
    const auto result = engine.reason_with(Inference::Mode::Deductive, {a});
    CHECK(!result.inferences.empty());
    for (const auto& inf : result.inferences) {
        CHECK(inf.mode == Inference::Mode::Deductive);
    }
}

NEXUS_TEST(reasoning_engine_prune_removes_weak) {
    AtomStore store;
    ReasoningEngine engine(store);

    Inference strong;
    strong.confidence = 0.9;
    Inference weak;
    weak.confidence = 0.01;

    const auto kept = engine.prune({strong, weak});
    CHECK_EQ(kept.size(), static_cast<std::size_t>(1));
}

// --- F3: principle induction and abstraction --------------------------------

NEXUS_TEST(inductive_induces_principle_from_shared_object) {
    AtomStore store;
    const ConceptId perro = store.add(make_concept("perro", ConceptKind::Entity)).id();
    const ConceptId gato = store.add(make_concept("gato", ConceptKind::Entity)).id();
    const ConceptId caballo = store.add(make_concept("caballo", ConceptKind::Entity)).id();
    const ConceptId animal = store.add(make_concept("animal", ConceptKind::Entity)).id();

    InductiveReasoner ind(store);
    const auto p = ind.induce_principle({
        {perro, animal, RelationKind::IsA},
        {gato, animal, RelationKind::IsA},
        {caballo, animal, RelationKind::IsA},
    });

    CHECK(p.valid);
    CHECK_EQ(p.support, static_cast<std::size_t>(3));
    CHECK(p.invariant_object == animal);
    CHECK(p.relation == RelationKind::IsA);
    CHECK(p.confidence > 0.5);
    CHECK(p.confidence < 1.0);
    CHECK(p.pattern.find("animal") != std::string::npos);
}

NEXUS_TEST(inductive_rejects_cases_without_common_object) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    const ConceptId c = store.add(make_concept("c", ConceptKind::Entity)).id();
    const ConceptId d = store.add(make_concept("d", ConceptKind::Entity)).id();

    InductiveReasoner ind(store);
    const auto p = ind.induce_principle({
        {a, c, RelationKind::IsA},
        {b, d, RelationKind::IsA},
    });

    CHECK(!p.valid);
    CHECK(p.explanation.find("no comparten") != std::string::npos);
}

NEXUS_TEST(inductive_requires_at_least_two_cases) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();

    InductiveReasoner ind(store);
    const auto p = ind.induce_principle({{a, b, RelationKind::IsA}});
    CHECK(!p.valid);
}

NEXUS_TEST(inductive_principle_applies_to_new_subject) {
    AtomStore store;
    const ConceptId perro = store.add(make_concept("perro", ConceptKind::Entity)).id();
    const ConceptId gato = store.add(make_concept("gato", ConceptKind::Entity)).id();
    const ConceptId animal = store.add(make_concept("animal", ConceptKind::Entity)).id();
    const ConceptId vaca = store.add(make_concept("vaca", ConceptKind::Entity)).id();

    InductiveReasoner ind(store);
    const auto p = ind.induce_principle({
        {perro, animal, RelationKind::IsA},
        {gato, animal, RelationKind::IsA},
    });
    CHECK(p.valid);

    // A concept never seen during induction: the principle still applies.
    const auto applied = ind.apply_principle(p, vaca);
    CHECK(applied.has_value());
    CHECK(*applied == RelationKind::IsA);
}

NEXUS_TEST(inductive_confidence_grows_with_support_but_never_certain) {
    AtomStore store;
    const ConceptId animal = store.add(make_concept("animal", ConceptKind::Entity)).id();
    std::vector<ConceptId> subs;
    for (int i = 0; i < 10; ++i) {
        subs.push_back(store.add(make_concept("s" + std::to_string(i), ConceptKind::Entity)).id());
    }

    InductiveReasoner ind(store);
    const auto two = ind.induce_principle({
        {subs[0], animal, RelationKind::IsA},
        {subs[1], animal, RelationKind::IsA},
    });
    std::vector<ObservedCase> many;
    for (auto s : subs) many.push_back({s, animal, RelationKind::IsA});
    const auto ten = ind.induce_principle(many);

    CHECK(ten.confidence > two.confidence);
    CHECK(ten.confidence < 1.0);
}
