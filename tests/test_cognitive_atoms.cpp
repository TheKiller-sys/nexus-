#include "test_harness.hpp"

#include "cognitive_atoms/atom_store.hpp"
#include "cognitive_atoms/concept.hpp"
#include "cognitive_atoms/evidence.hpp"
#include "cognitive_atoms/hypothesis.hpp"
#include "cognitive_atoms/relation.hpp"
#include "infrastructure/error.hpp"

using namespace nexus;

namespace {

Concept make_concept(const std::string& name, ConceptKind kind) {
    Concept c = Concept::create(name, kind, Provenance::user("test"));
    c.set_canonical(canonicalize(name));
    return c;
}

}  // namespace

NEXUS_TEST(canonicalize_normalizes_text) {
    CHECK_EQ(canonicalize("  Perro  "), std::string("perro"));
    CHECK_EQ(canonicalize("ÁRBOL"), std::string("arbol"));
    CHECK_EQ(canonicalize("Ratón Pérez"), std::string("raton perez"));
    CHECK_EQ(canonicalize(""), std::string(""));
    CHECK_EQ(canonicalize("a   b"), std::string("a b"));
}

NEXUS_TEST(concept_similarity_is_bounded) {
    Concept a = make_concept("perro", ConceptKind::Entity);
    Concept b = make_concept("gato", ConceptKind::Entity);
    a.add_feature("animal", 1.0);
    a.add_feature("mascota", 0.8);
    b.add_feature("animal", 1.0);
    b.add_feature("mascota", 0.6);

    const double sim = a.similarity(b);
    CHECK(sim > 0.9);
    CHECK(sim <= 1.0);

    Concept c = make_concept("roca", ConceptKind::Entity);
    c.add_feature("mineral", 1.0);
    CHECK_LT(a.similarity(c), 0.1);
}

NEXUS_TEST(concept_identical_canonical_is_similar) {
    Concept a = make_concept("agua", ConceptKind::Entity);
    Concept b = make_concept("agua", ConceptKind::Entity);
    CHECK_NEAR(a.similarity(b), 1.0, 1e-9);
}

NEXUS_TEST(store_add_and_find_concept) {
    AtomStore store;
    Concept c = make_concept("perro", ConceptKind::Entity);
    const ConceptId id = store.add(std::move(c)).id();

    CHECK(store.find(id) != nullptr);
    CHECK_EQ(store.find(id)->name(), std::string("perro"));
    CHECK(store.find_by_canonical("perro") != nullptr);
    CHECK_EQ(store.concept_count(), static_cast<std::size_t>(1));
    CHECK_EQ(store.find_by_name("perro").size(), static_cast<std::size_t>(1));
}

NEXUS_TEST(store_add_or_merge_deduplicates) {
    AtomStore store;
    Concept a = make_concept("perro", ConceptKind::Entity);
    a.add_feature("animal", 1.0);
    auto [id1, created1] = store.add_or_merge(std::move(a));
    CHECK(created1);

    Concept b = make_concept("perro", ConceptKind::Entity);
    b.add_feature("mascota", 1.0);
    auto [id2, created2] = store.add_or_merge(std::move(b));
    CHECK(!created2);
    CHECK_EQ(id1, id2);
    CHECK_EQ(store.concept_count(), static_cast<std::size_t>(1));
    CHECK_EQ(store.find(id1)->features().size(), static_cast<std::size_t>(2));
}

NEXUS_TEST(store_relations_and_traversal) {
    AtomStore store;
    const ConceptId perro = store.add(make_concept("perro", ConceptKind::Entity)).id();
    const ConceptId animal = store.add(make_concept("animal", ConceptKind::Entity)).id();
    const ConceptId mascota = store.add(make_concept("mascota", ConceptKind::Entity)).id();

    Relation r1 = Relation::create(perro, animal, RelationKind::IsA, Provenance::user("test"));
    store.add(std::move(r1));
    Relation r2 = Relation::create(perro, mascota, RelationKind::IsA, Provenance::user("test"));
    store.add(std::move(r2));

    CHECK_EQ(store.relation_count(), static_cast<std::size_t>(2));
    CHECK_EQ(store.out_edges(perro).size(), static_cast<std::size_t>(2));
    CHECK_EQ(store.out_edges(perro, RelationKind::IsA).size(), static_cast<std::size_t>(2));
    CHECK_EQ(store.in_edges(animal).size(), static_cast<std::size_t>(1));

    const auto neighbours = store.neighbours(perro, 1, 10);
    CHECK_EQ(neighbours.size(), static_cast<std::size_t>(2));
}

NEXUS_TEST(store_remove_concept_cleans_relations) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();
    Relation r = Relation::create(a, b, RelationKind::IsA, Provenance::user("test"));
    store.add(std::move(r));

    CHECK(store.remove(a));
    CHECK_EQ(store.concept_count(), static_cast<std::size_t>(1));
    CHECK_EQ(store.relation_count(), static_cast<std::size_t>(0));
}

NEXUS_TEST(relation_symmetry) {
    Relation similar = Relation::create(ConceptId(1), ConceptId(2), RelationKind::Similar,
                                        Provenance::user("test"));
    CHECK(similar.is_symmetric());

    Relation isa = Relation::create(ConceptId(1), ConceptId(2), RelationKind::IsA,
                                    Provenance::user("test"));
    CHECK(!isa.is_symmetric());

    Relation reversed = Relation::create(ConceptId(2), ConceptId(1), RelationKind::Similar,
                                         Provenance::user("test"));
    CHECK(similar.same_edge(reversed));
    CHECK(!isa.same_edge(reversed));
}

NEXUS_TEST(confidence_from_evidence_is_calibrated) {
    const auto none = Confidence::from_evidence(0.0, 0.0);
    CHECK_NEAR(none.value, 0.5, 1e-9);

    const auto strong = Confidence::from_evidence(10.0, 0.0);
    CHECK_GT(strong.value, 0.8);
    CHECK_LT(strong.value, 1.0);

    const auto weak = Confidence::from_evidence(0.0, 10.0);
    CHECK_LT(weak.value, 0.2);

    const auto revised = strong.revised_with(0.0, 10.0);
    CHECK_LT(revised.value, strong.value);
}

NEXUS_TEST(hypothesis_score_responds_to_evidence) {
    Hypothesis h = Hypothesis::create("el agua hierve", Provenance::synthesis("test"));
    const double baseScore = h.score();

    h.confidence() = Confidence::from_evidence(5.0, 0.0);
    h.set_novelty(0.8);
    CHECK_GT(h.score(), baseScore);

    h.set_status(Hypothesis::Status::Rejected);
    CHECK_NEAR(h.score(), 0.0, 1e-9);
}

NEXUS_TEST(evidence_signed_strength) {
    const auto support = Evidence::create("dato", Evidence::Polarity::Supports,
                                          Evidence::Kind::Observation, 0.8,
                                          Provenance::user("test"));
    CHECK_NEAR(support.signed_strength(), 0.8, 1e-9);

    const auto refute = Evidence::create("contra", Evidence::Polarity::Refutes,
                                         Evidence::Kind::Counterexample, 0.6,
                                         Provenance::user("test"));
    CHECK_NEAR(refute.signed_strength(), -0.6, 1e-9);

    const auto neutral = Evidence::create("nada", Evidence::Polarity::Neutral,
                                          Evidence::Kind::Observation, 0.9,
                                          Provenance::user("test"));
    CHECK_NEAR(neutral.signed_strength(), 0.0, 1e-9);
}

NEXUS_TEST(store_refresh_hypothesis_from_evidence) {
    AtomStore store;
    Hypothesis h = Hypothesis::create("X causa Y", Provenance::synthesis("test"));
    const HypothesisId id = store.add(std::move(h)).id();

    Evidence e1 = Evidence::create("obs1", Evidence::Polarity::Supports,
                                   Evidence::Kind::Observation, 0.9, Provenance::user("test"));
    const EvidenceId eid1 = store.add(std::move(e1)).id();

    Hypothesis* stored = store.find(id);
    stored->add_evidence(eid1);
    store.refresh_hypothesis(id);

    const Hypothesis* after = store.find(id);
    CHECK_GT(after->confidence().value, 0.5);
    CHECK(after->status() == Hypothesis::Status::Supported);
}

NEXUS_TEST(store_detects_is_a_cycle) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    const ConceptId b = store.add(make_concept("b", ConceptKind::Entity)).id();

    Relation r1 = Relation::create(a, b, RelationKind::IsA, Provenance::user("test"));
    store.add(std::move(r1));
    Relation r2 = Relation::create(b, a, RelationKind::IsA, Provenance::user("test"));
    store.add(std::move(r2));

    const auto contradictions = store.detect_contradictions();
    CHECK(!contradictions.empty());
    bool foundCycle = false;
    for (const auto& c : contradictions) {
        if (c.type == Contradiction::Type::CyclicIsA) foundCycle = true;
    }
    CHECK(foundCycle);
}

NEXUS_TEST(store_detects_duplicates) {
    AtomStore store;
    Concept a = make_concept("coche", ConceptKind::Entity);
    a.add_feature("vehiculo", 1.0);
    a.add_feature("ruedas", 1.0);
    store.add(std::move(a));

    Concept b = make_concept("automovil", ConceptKind::Entity);
    b.add_feature("vehiculo", 1.0);
    b.add_feature("ruedas", 1.0);
    store.add(std::move(b));

    const auto duplicates = store.detect_duplicates(0.9);
    CHECK_EQ(duplicates.size(), static_cast<std::size_t>(1));
    CHECK(duplicates.front().type == Contradiction::Type::DuplicateConcept);
}

NEXUS_TEST(store_respects_concept_capacity) {
    AtomStore store(2);
    store.add(make_concept("a", ConceptKind::Entity));
    store.add(make_concept("b", ConceptKind::Entity));

    bool threw = false;
    try {
        store.add(make_concept("c", ConceptKind::Entity));
    } catch (const NexusError& e) {
        threw = e.code() == ErrorCode::ResourceExhausted;
    }
    CHECK(threw);
}
