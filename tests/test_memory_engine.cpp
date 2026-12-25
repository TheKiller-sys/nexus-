#include "test_harness.hpp"

#include "memory_engine/associative_memory.hpp"
#include "memory_engine/episodic_memory.hpp"
#include "memory_engine/memory_engine.hpp"
#include "memory_engine/predictive_memory.hpp"
#include "memory_engine/procedural_memory.hpp"
#include "memory_engine/semantic_memory.hpp"

using namespace nexus;

namespace {

Concept make_concept(const std::string& name, ConceptKind kind) {
    Concept c = Concept::create(name, kind, Provenance::user("test"));
    c.set_canonical(canonicalize(name));
    return c;
}

}  // namespace

NEXUS_TEST(episodic_records_and_recalls) {
    EpisodicMemory mem(100);
    const EpisodeId id = mem.record("el perro ladró", {ConceptId(1), ConceptId(2)},
                                    TraceId{}, 0.8);
    CHECK(id.valid());
    CHECK_EQ(mem.size(), static_cast<std::size_t>(1));

    const Episode* ep = mem.get(id);
    CHECK(ep != nullptr);
    CHECK_EQ(ep->summary, std::string("el perro ladró"));

    const auto recalled = mem.recall({ConceptId(1)}, 5);
    CHECK_EQ(recalled.size(), static_cast<std::size_t>(1));
}

NEXUS_TEST(episodic_respects_capacity) {
    EpisodicMemory mem(3);
    for (int i = 0; i < 10; ++i) {
        mem.record("episodio " + std::to_string(i), {ConceptId(1)}, TraceId{}, 0.5);
    }
    CHECK_EQ(mem.size(), static_cast<std::size_t>(3));
}

NEXUS_TEST(episodic_decay_forgets_low_activation) {
    EpisodicMemory mem(100);
    mem.record("viejo", {ConceptId(1)}, TraceId{}, 0.01);
    const std::size_t forgotten = mem.decay(1.0, 0.5);
    CHECK_EQ(forgotten, static_cast<std::size_t>(1));
    CHECK_EQ(mem.size(), static_cast<std::size_t>(0));
}

NEXUS_TEST(episodic_recall_reinforces) {
    EpisodicMemory mem(100);
    mem.record("evento", {ConceptId(1)}, TraceId{}, 0.3);
    const auto before = mem.recent(1).front()->activation;
    mem.recall({ConceptId(1)}, 1);
    const auto after = mem.recent(1).front()->activation;
    CHECK_GT(after, before);
}

NEXUS_TEST(associative_memory_links_concepts) {
    AssociativeMemory mem;
    mem.associate(ConceptId(1), ConceptId(2), 1.0);
    mem.associate(ConceptId(1), ConceptId(2), 1.0);

    CHECK_GT(mem.strength(ConceptId(1), ConceptId(2)), 0.0);
    CHECK_NEAR(mem.strength(ConceptId(2), ConceptId(1)),
               mem.strength(ConceptId(1), ConceptId(2)), 1e-9);

    const auto associates = mem.associates(ConceptId(1), 5);
    CHECK_EQ(associates.size(), static_cast<std::size_t>(1));
    CHECK_EQ(associates.front().first, ConceptId(2));
}

NEXUS_TEST(associative_memory_ignores_self_links) {
    AssociativeMemory mem;
    mem.associate(ConceptId(1), ConceptId(1), 1.0);
    CHECK_EQ(mem.pair_count(), static_cast<std::size_t>(0));
}

NEXUS_TEST(associative_memory_decay_removes_weak) {
    AssociativeMemory mem;
    mem.associate(ConceptId(1), ConceptId(2), 0.1);
    mem.decay(0.1);
    CHECK_EQ(mem.pair_count(), static_cast<std::size_t>(0));
}

NEXUS_TEST(procedural_memory_tracks_success) {
    ProceduralMemory mem;
    const auto id = mem.define("hervir agua", {"llenar olla", "encender fuego", "esperar"},
                               {ConceptId(1)});
    CHECK(id.valid());

    const Procedure* p = mem.get(id);
    CHECK(p != nullptr);
    CHECK_EQ(p->steps.size(), static_cast<std::size_t>(3));

    mem.record_outcome(id, true);
    mem.record_outcome(id, true);
    mem.record_outcome(id, false);
    CHECK_NEAR(mem.get(id)->success_rate(), 2.0 / 3.0, 1e-6);
}

NEXUS_TEST(procedural_memory_applicable_by_context) {
    ProceduralMemory mem;
    mem.define("hervir", {"paso1"}, {ConceptId(1), ConceptId(2)});
    mem.define("freir", {"paso1"}, {ConceptId(3)});

    const auto applicable = mem.applicable({ConceptId(1), ConceptId(2)}, 5);
    CHECK_EQ(applicable.size(), static_cast<std::size_t>(1));
    CHECK_EQ(applicable.front()->name, std::string("hervir"));
}

NEXUS_TEST(predictive_memory_calibration) {
    PredictiveMemory mem;
    const auto id1 = mem.record("lloverá", {ConceptId(1)}, 0.9);
    const auto id2 = mem.record("nevará", {ConceptId(1)}, 0.1);

    CHECK_EQ(mem.resolved_count(), static_cast<std::size_t>(0));
    CHECK(mem.resolve(id1, true));
    CHECK(mem.resolve(id2, false));

    CHECK_EQ(mem.resolved_count(), static_cast<std::size_t>(2));
    CHECK_LT(mem.calibration_error(), 0.2);
    CHECK_GT(mem.accuracy(0.3), 0.9);
}

NEXUS_TEST(semantic_memory_lookup_and_spread) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    const ConceptId c = store.add(make_concept("c", ConceptKind::Entity)).id();

    Relation r1 = Relation::create(a, b, RelationKind::IsA, Provenance::user("test"));
    store.add(std::move(r1));
    Relation r2 = Relation::create(b, c, RelationKind::IsA, Provenance::user("test"));
    store.add(std::move(r2));

    SemanticMemory mem(store);
    CHECK(mem.lookup("a").has_value());
    CHECK(!mem.lookup("zzz").has_value());

    const auto hits = mem.spread_activation({a}, 2, 10);
    CHECK_GT(hits.size(), static_cast<std::size_t>(0));
    // Nearest neighbour should score higher than the distant one.
    CHECK_GT(hits.front().score, 0.0);
}

NEXUS_TEST(semantic_memory_consolidate_merges) {
    AtomStore store;
    Concept a = make_concept("coche", ConceptKind::Entity);
    a.add_feature("vehiculo", 1.0);
    a.add_feature("ruedas", 1.0);
    store.add(std::move(a));

    Concept b = make_concept("automovil", ConceptKind::Entity);
    b.add_feature("vehiculo", 1.0);
    b.add_feature("ruedas", 1.0);
    store.add(std::move(b));

    SemanticMemory mem(store);
    const std::size_t merged = mem.consolidate(0.9);
    CHECK_EQ(merged, static_cast<std::size_t>(1));
    CHECK_EQ(store.concept_count(), static_cast<std::size_t>(1));
}

NEXUS_TEST(memory_engine_encode_and_recall) {
    AtomStore store;
    MemoryEngine mem(store);

    const ConceptId a = store.add(make_concept("perro", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("ladrido", ConceptKind::Entity)).id();

    const auto ep = mem.encode_experience("el perro ladró", {a, b}, TraceId{}, 0.9);
    CHECK(ep.valid());
    CHECK_EQ(mem.episodic().size(), static_cast<std::size_t>(1));

    const auto recalls = mem.recall({a}, 10);
    CHECK_GT(recalls.size(), static_cast<std::size_t>(0));
}

NEXUS_TEST(memory_engine_reconstruct) {
    AtomStore store;
    MemoryEngine mem(store);
    const ConceptId a = store.add(make_concept("agua", ConceptKind::Entity)).id();
    const auto ep = mem.encode_experience("el agua hierve", {a}, TraceId{}, 0.7);

    const auto text = mem.reconstruct(ep);
    CHECK(text.find("agua") != std::string::npos);
    CHECK(text.find("hierve") != std::string::npos);
}

NEXUS_TEST(memory_engine_serialize_roundtrip) {
    AtomStore store;
    MemoryEngine mem(store);
    const ConceptId a = store.add(make_concept("x", ConceptKind::Entity)).id();
    mem.encode_experience("evento uno", {a}, TraceId{}, 0.5);

    const auto data = mem.serialize();
    // V2 covers all five memory subsystems; V1 covered episodes only.
    CHECK(data.find("NEXUS_MEMORY_V2") != std::string::npos);

    MemoryEngine other(store);
    other.deserialize(data);
    CHECK_EQ(other.episodic().size(), static_cast<std::size_t>(1));
}

NEXUS_TEST(memory_engine_serialize_preserves_all_subsystems) {
    AtomStore store;
    MemoryEngine mem(store);
    const ConceptId a = store.add(make_concept("perro", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("animal", ConceptKind::Entity)).id();

    // Episode with a trace, an association, a procedure with a track record,
    // and a resolved prediction: one of each subsystem.
    const EpisodeId ep = mem.episodic().record("perro es animal", {a, b}, TraceId(77), 0.8);
    mem.associative().associate(a, b, 0.75);
    const ProcedureId proc = mem.procedural().define("clasificar", {"mirar", "decidir"}, {a});
    mem.procedural().record_outcome(proc, true);
    mem.procedural().record_outcome(proc, true);
    const std::uint64_t pred = mem.record_prediction("perro sera animal", {a}, 0.9);
    mem.resolve_prediction(pred, true);

    const auto data = mem.serialize();

    MemoryEngine other(store);
    other.deserialize(data);

    // Episode identity and trace survive.
    const Episode* restored = other.episodic().get(ep);
    CHECK(restored != nullptr);
    if (restored) {
        CHECK_EQ(restored->summary, std::string("perro es animal"));
        CHECK_EQ(restored->trace.value(), static_cast<std::uint64_t>(77));
        CHECK_EQ(restored->concepts.size(), static_cast<std::size_t>(2));
    }

    // Association strength survives.
    CHECK(other.associative().strength(a, b) > 0.5);

    // Procedure name, steps and success counters survive.
    const Procedure* rp = other.procedural().find_by_name("clasificar");
    CHECK(rp != nullptr);
    if (rp) {
        CHECK_EQ(rp->steps.size(), static_cast<std::size_t>(2));
        CHECK_EQ(rp->successes, static_cast<std::uint32_t>(2));
        CHECK_EQ(rp->invocations, static_cast<std::uint32_t>(2));
    }

    // Calibration history survives: one resolved prediction, error 0.1.
    CHECK_EQ(other.predictive().resolved_count(), static_cast<std::size_t>(1));
    CHECK(other.predictive().calibration_error() < 0.2);
}