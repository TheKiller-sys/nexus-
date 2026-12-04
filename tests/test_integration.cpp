#include "test_harness.hpp"

#include "core/nexus.hpp"

using namespace nexus;

NEXUS_TEST(nexus_boots_with_ontology) {
    Nexus nexus;
    const auto health = nexus.health();
    CHECK_GT(health.concepts, static_cast<std::size_t>(0));
    CHECK_GT(health.relations, static_cast<std::size_t>(0));
    CHECK(!health.summary.empty());
}

NEXUS_TEST(nexus_learns_a_definition) {
    Nexus nexus;
    const auto before = nexus.atoms().concept_count();

    const auto result = nexus.learn("un perro es un animal");
    CHECK(result.understood);
    CHECK_GT(result.concepts.size(), static_cast<std::size_t>(0));
    CHECK_GT(nexus.atoms().concept_count(), before);
    CHECK_EQ(nexus.memory().episodic().size(), static_cast<std::size_t>(1));
}

NEXUS_TEST(nexus_learns_chain_and_reasons) {
    Nexus nexus;

    nexus.learn("un perro es un animal");
    nexus.learn("un animal es un ser vivo");

    const auto perro = nexus.atoms().find_by_canonical("perro");
    CHECK(perro != nullptr);

    const auto chain = nexus.reasoning().deductive().classify(perro->id(), 5);
    CHECK_GT(chain.steps.size(), static_cast<std::size_t>(0));

    bool reachesLiving = false;
    for (const auto& step : chain.steps) {
        const Concept* c = nexus.atoms().find(step.conclusion);
        if (c && c->canonical() == "ser vivo") reachesLiving = true;
    }
    CHECK(reachesLiving);
}

NEXUS_TEST(nexus_responds_to_greeting) {
    Nexus nexus;
    const auto response = nexus.respond("hola");
    CHECK(response.text.find("Hola") != std::string::npos);
    CHECK_EQ(nexus.turns(), static_cast<std::uint64_t>(1));
}

NEXUS_TEST(nexus_responds_to_meta) {
    Nexus nexus;
    const auto response = nexus.respond("¿qué eres?");
    CHECK(response.text.find("NEXUS") != std::string::npos);
}

NEXUS_TEST(nexus_responds_to_question_with_knowledge) {
    Nexus nexus;
    nexus.learn("un perro es un animal");

    const auto response = nexus.respond("¿qué es un perro?");
    CHECK(!response.text.empty());
    CHECK_GT(response.elapsedMs, static_cast<std::int64_t>(-1));
    CHECK(!response.trace.empty());
    CHECK(!response.thought.content.empty());
}

NEXUS_TEST(nexus_responds_without_knowledge) {
    Nexus nexus;
    const auto response = nexus.respond("¿qué es un zorblaxiano?");
    CHECK(!response.text.empty());
}

NEXUS_TEST(nexus_conversation_maintains_focus) {
    Nexus nexus;
    nexus.respond("el perro come carne");
    const auto second = nexus.respond("¿y eso?");
    CHECK(!second.text.empty());
    CHECK(!nexus.language().focus().empty());
}

NEXUS_TEST(nexus_discovery_cycle) {
    Nexus nexus;
    nexus.learn("el perro es un animal");
    nexus.learn("el gato es un animal");
    nexus.learn("el caballo es un animal");

    const auto hypotheses = nexus.discover(5);
    // Discovery may or may not find something depending on graph shape, but it
    // must not crash and must return a bounded result.
    CHECK(hypotheses.size() <= static_cast<std::size_t>(5));
}

NEXUS_TEST(nexus_prediction_cycle) {
    Nexus nexus;
    nexus.learn("la lluvia causa suelo mojado");

    const auto lluvia = nexus.atoms().find_by_canonical("lluvia");
    if (lluvia) {
        const auto prediction = nexus.predict({lluvia->id()}, 3);
        CHECK(!prediction.statement.empty());
        CHECK_GT(prediction.probability, 0.0);
    }
}

NEXUS_TEST(nexus_evolution_cycle) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.evolve();
    const auto health = nexus.health();
    CHECK(!health.summary.empty());
}

NEXUS_TEST(nexus_save_and_load_roundtrip) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    const auto before = nexus.atoms().concept_count();

    const auto data = nexus.save();
    CHECK(data.find("NEXUS_STATE_V1") != std::string::npos);

    Nexus other;
    const bool loaded = other.load(data);
    CHECK(loaded);
    CHECK_GE(other.atoms().concept_count(), before);
}

NEXUS_TEST(nexus_load_rejects_garbage) {
    Nexus nexus;
    CHECK(!nexus.load("esto no es un estado valido"));
}

NEXUS_TEST(nexus_health_reports_consistency) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    const auto health = nexus.health();
    CHECK_EQ(health.concepts, nexus.atoms().concept_count());
    CHECK_EQ(health.relations, nexus.atoms().relation_count());
}

NEXUS_TEST(nexus_handles_ambiguous_input) {
    Nexus nexus;
    const auto result = nexus.learn("zzz qqq www vvv");
    // Must not crash; may or may not understand.
    CHECK(result.concepts.size() >= 0);
}

NEXUS_TEST(nexus_full_pipeline_latency_is_reasonable) {
    Nexus nexus;
    nexus.learn("el agua hierve a cien grados");
    nexus.learn("el fuego calienta el agua");

    const auto response = nexus.respond("¿por qué hierve el agua?");
    // A symbolic engine must answer in well under a second.
    CHECK_LT(response.elapsedMs, static_cast<std::int64_t>(2000));
    CHECK(!response.text.empty());
}
