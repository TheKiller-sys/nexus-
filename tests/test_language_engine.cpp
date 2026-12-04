#include "test_harness.hpp"

#include "language_engine/generator.hpp"
#include "language_engine/language_engine.hpp"
#include "semantic_engine/semantic_engine.hpp"

using namespace nexus;

namespace {

Concept make_concept(const std::string& name, ConceptKind kind) {
    Concept c = Concept::create(name, kind, Provenance::user("test"));
    c.set_canonical(canonicalize(name));
    return c;
}

}  // namespace

NEXUS_TEST(generator_hedges_by_confidence) {
    CHECK(LanguageGenerator::hedge(0.95, false).find("seguro") != std::string::npos);
    CHECK(LanguageGenerator::hedge(0.6, false).find("diría") != std::string::npos);
    CHECK(LanguageGenerator::hedge(0.1, false).find("no lo sé") != std::string::npos);
    CHECK(LanguageGenerator::hedge(0.95, true).find("certeza") != std::string::npos);
}

NEXUS_TEST(generator_realizes_thought) {
    AtomStore store;
    const ConceptId perro = store.add(make_concept("perro", ConceptKind::Entity)).id();
    LanguageGenerator generator(store);

    Thought thought;
    thought.concepts = {perro};
    thought.confidence = 0.85;

    Inference inf;
    inf.conclusion = perro;
    inf.confidence = 0.85;
    inf.mode = Inference::Mode::Deductive;
    thought.inferences.push_back(inf);

    const auto text = generator.realize(thought);
    CHECK(text.find("perro") != std::string::npos);
    CHECK(!text.empty());
}

NEXUS_TEST(generator_handles_empty_thought) {
    AtomStore store;
    LanguageGenerator generator(store);
    Thought thought;
    const auto text = generator.realize(thought);
    CHECK(text.find("No tengo conocimiento") != std::string::npos);
}

NEXUS_TEST(generator_realizes_inference_with_mode) {
    AtomStore store;
    const ConceptId a = store.add(make_concept("a", ConceptKind::Entity)).id();
    LanguageGenerator generator(store);

    Inference inf;
    inf.conclusion = a;
    inf.confidence = 0.7;
    inf.mode = Inference::Mode::Abductive;

    const auto text = generator.realize_inference(inf);
    CHECK(text.find("mejor explicación") != std::string::npos);
}

NEXUS_TEST(language_engine_understands_and_expresses) {
    AtomStore store;
    SemanticEngine semantic(store);
    LanguageEngine language(store, semantic);

    const auto frame = language.understand("el perro come carne");
    CHECK(!frame.empty());

    Thought thought;
    thought.confidence = 0.7;
    const auto text = language.express(thought);
    CHECK(!text.empty());
}

NEXUS_TEST(language_engine_tracks_focus) {
    AtomStore store;
    SemanticEngine semantic(store);
    LanguageEngine language(store, semantic);

    Turn turn;
    turn.input = "el perro come carne";
    turn.frame = language.understand(turn.input);
    language.record_turn(std::move(turn));

    const auto focus = language.focus();
    CHECK(!focus.empty());
    CHECK_EQ(language.history().size(), static_cast<std::size_t>(1));
}

NEXUS_TEST(language_engine_resolves_pronoun) {
    AtomStore store;
    SemanticEngine semantic(store);
    LanguageEngine language(store, semantic);

    Turn turn;
    turn.input = "el perro come carne";
    turn.frame = language.understand(turn.input);
    language.record_turn(std::move(turn));

    const auto resolved = language.resolve_pronoun("eso");
    CHECK(resolved.has_value());
}

NEXUS_TEST(language_engine_adapts_register) {
    AtomStore store;
    SemanticEngine semantic(store);
    LanguageEngine language(store, semantic);

    language.adapt_register("sí");
    CHECK_EQ(language.options().register_, std::string("simple"));

    language.adapt_register(
        "Considero que la argumentación epistemológica requiere una elaboración conceptual "
        "considerablemente más detallada y rigurosa.");
    CHECK_EQ(language.options().register_, std::string("formal"));
}

NEXUS_TEST(language_engine_detects_followup) {
    AtomStore store;
    SemanticEngine semantic(store);
    LanguageEngine language(store, semantic);

    Turn first;
    first.input = "el perro come carne";
    first.frame = language.understand(first.input);
    language.record_turn(std::move(first));

    const auto followup = language.understand("¿y eso?");
    CHECK(language.refers_to_previous(followup));
}
