#include "test_harness.hpp"

#include "semantic_engine/entity_extractor.hpp"
#include "semantic_engine/intent_classifier.hpp"
#include "semantic_engine/lexicon.hpp"
#include "semantic_engine/parser.hpp"
#include "semantic_engine/semantic_engine.hpp"
#include "semantic_engine/tokenizer.hpp"

using namespace nexus;

NEXUS_TEST(tokenizer_splits_words_and_punctuation) {
    const auto tokens = tokenize("El perro corre.");
    // El, space, perro, space, corre, .
    CHECK_GT(tokens.size(), static_cast<std::size_t>(4));

    std::size_t words = 0;
    std::size_t punct = 0;
    for (const auto& t : tokens) {
        if (t.kind == TokenKind::Word) ++words;
        if (t.kind == TokenKind::Punctuation) ++punct;
    }
    CHECK_EQ(words, static_cast<std::size_t>(3));
    CHECK_EQ(punct, static_cast<std::size_t>(1));
}

NEXUS_TEST(tokenizer_handles_numbers) {
    const auto tokens = tokenize("hay 42 grados");
    bool foundNumber = false;
    for (const auto& t : tokens) {
        if (t.kind == TokenKind::Number && t.text == "42") foundNumber = true;
    }
    CHECK(foundNumber);
}

NEXUS_TEST(split_sentences_works) {
    const auto sentences = split_sentences("El perro corre. El gato duerme. ¿Y el pájaro?");
    CHECK_EQ(sentences.size(), static_cast<std::size_t>(3));
    CHECK_EQ(sentences[0], std::string("El perro corre."));
}

NEXUS_TEST(lexicon_recognizes_closed_class) {
    const Lexicon lexicon;
    CHECK(lexicon.lookup("el").pos == PartOfSpeech::Determiner);
    CHECK(lexicon.lookup("de").pos == PartOfSpeech::Preposition);
    CHECK(lexicon.lookup("y").pos == PartOfSpeech::Conjunction);
    CHECK(lexicon.is_stopword("el"));
    CHECK(!lexicon.is_stopword("perro"));
}

NEXUS_TEST(lexicon_infers_pos_from_suffix) {
    const Lexicon lexicon;
    CHECK(lexicon.lookup("corriendo").pos == PartOfSpeech::Verb);
    CHECK(lexicon.lookup("rápidamente").pos == PartOfSpeech::Adverb);
    CHECK(lexicon.lookup("hermoso").pos == PartOfSpeech::Adjective);
    CHECK(lexicon.lookup("palabra_desconocida").pos == PartOfSpeech::Noun);
}

NEXUS_TEST(lexicon_detects_negation) {
    const Lexicon lexicon;
    CHECK(lexicon.is_negation("no"));
    CHECK(lexicon.is_negation("nunca"));
    CHECK(!lexicon.is_negation("siempre"));
}

NEXUS_TEST(parser_finds_root_verb) {
    const Lexicon lexicon;
    const Parser parser(lexicon);
    const auto parsed = parser.parse("El perro corre rápido");

    CHECK(parsed.root >= 0);
    const auto& root = parsed.nodes[static_cast<std::size_t>(parsed.root)];
    CHECK(root.pos == PartOfSpeech::Verb);
    CHECK_EQ(root.lemma, std::string("correr"));
}

NEXUS_TEST(parser_attaches_subject_and_object) {
    const Lexicon lexicon;
    const Parser parser(lexicon);
    const auto parsed = parser.parse("El perro come carne");

    const auto subject = parsed.first_child(parsed.root, "nsubj");
    CHECK(subject.has_value());
    CHECK_EQ(parsed.nodes[static_cast<std::size_t>(*subject)].lemma, std::string("perro"));

    const auto object = parsed.first_child(parsed.root, "dobj");
    CHECK(object.has_value());
    CHECK_EQ(parsed.nodes[static_cast<std::size_t>(*object)].lemma, std::string("carne"));
}

NEXUS_TEST(parser_handles_empty_input) {
    const Lexicon lexicon;
    const Parser parser(lexicon);
    const auto parsed = parser.parse("");
    CHECK(parsed.nodes.empty());
    CHECK_EQ(parsed.root, -1);
}

NEXUS_TEST(intent_classifier_detects_question) {
    const Lexicon lexicon;
    const Parser parser(lexicon);
    const IntentClassifier classifier;

    const auto parsed = parser.parse("¿Por qué hierve el agua?");
    const auto result = classifier.classify("¿Por qué hierve el agua?", parsed);
    CHECK(result.intent == Intent::CausalQuery);
    CHECK_GT(result.confidence, 0.5);
}

NEXUS_TEST(intent_classifier_detects_definition) {
    const Lexicon lexicon;
    const Parser parser(lexicon);
    const IntentClassifier classifier;

    const std::string text = "un perro es un animal";
    const auto parsed = parser.parse(text);
    const auto result = classifier.classify(text, parsed);
    CHECK(result.intent == Intent::Definition);
}

NEXUS_TEST(intent_classifier_detects_greeting) {
    const Lexicon lexicon;
    const Parser parser(lexicon);
    const IntentClassifier classifier;
    const std::string text = "hola";
    const auto result = classifier.classify(text, parser.parse(text));
    CHECK(result.intent == Intent::Greeting);
}

NEXUS_TEST(entity_extractor_finds_nouns) {
    const Lexicon lexicon;
    const Parser parser(lexicon);
    const EntityExtractor extractor;

    const std::string text = "El perro come carne";
    const auto parsed = parser.parse(text);
    const auto mentions = extractor.extract(text, parsed);
    CHECK_GT(mentions.size(), static_cast<std::size_t>(1));
}

NEXUS_TEST(semantic_engine_builds_frame) {
    AtomStore store;
    SemanticEngine engine(store);

    const auto frame = engine.interpret("el perro come carne");
    CHECK(!frame.empty());
    CHECK(frame.agent.has_value());
    CHECK(frame.patient.has_value());
    CHECK(frame.predicate.has_value());
    CHECK_GT(frame.entities.size(), static_cast<std::size_t>(0));
}

NEXUS_TEST(semantic_engine_creates_is_a_relation) {
    AtomStore store;
    SemanticEngine engine(store);

    const auto frame = engine.interpret("un perro es un animal");
    CHECK(frame.intent == Intent::Definition);
    CHECK(!frame.relations.empty());

    bool foundIsA = false;
    for (auto rid : frame.relations) {
        const Relation* r = store.find(rid);
        if (r && r->kind() == RelationKind::IsA) foundIsA = true;
    }
    CHECK(foundIsA);
}

NEXUS_TEST(semantic_engine_reuses_existing_concepts) {
    AtomStore store;
    SemanticEngine engine(store);

    engine.interpret("el perro come carne");
    const std::size_t afterFirst = store.concept_count();
    engine.interpret("el perro corre");
    // "perro" must be reused, not duplicated.
    CHECK_EQ(store.concept_count(), afterFirst + 1);
}

NEXUS_TEST(semantic_engine_tracks_ambiguity) {
    AtomStore store;
    SemanticEngine engine(store);
    engine.interpret("zzz qqq www");
    const auto report = engine.last_ambiguity();
    CHECK_GT(report.score, 0.0);
    CHECK(!report.reasons.empty());
}

NEXUS_TEST(semantic_engine_interpret_text_multiple_sentences) {
    AtomStore store;
    SemanticEngine engine(store);
    const auto frames = engine.interpret_text("El perro come. El gato duerme.");
    CHECK_EQ(frames.size(), static_cast<std::size_t>(2));
}

NEXUS_TEST(lexicon_learn_word_registers_new_noun) {
    Lexicon lexicon;
    CHECK(!lexicon.lookup("glifo").learned);
    const bool isNew = lexicon.learn_word("glifo", PartOfSpeech::Noun, 0.3);
    CHECK(isNew);
    CHECK(lexicon.lookup("glifo").learned);
    CHECK(lexicon.lookup("glifo").pos == PartOfSpeech::Noun);
    CHECK_EQ(lexicon.learned_size(), static_cast<std::size_t>(1));
}

NEXUS_TEST(lexicon_learn_word_never_overrides_seed) {
    Lexicon lexicon;
    // "perro" is a seed noun; learn_word must not touch it.
    const bool isNew = lexicon.learn_word("perro", PartOfSpeech::Verb, 0.9);
    CHECK(!isNew);
    CHECK(lexicon.lookup("perro").pos == PartOfSpeech::Noun);
    CHECK(!lexicon.lookup("perro").learned);
}

NEXUS_TEST(lexicon_learn_word_reinforces_learned_entry) {
    Lexicon lexicon;
    lexicon.learn_word("glifo", PartOfSpeech::Noun, 0.3);
    const double before = lexicon.lookup("glifo").frequency;
    lexicon.learn_word("glifo", PartOfSpeech::Noun, 0.2);
    CHECK_GT(lexicon.lookup("glifo").frequency, before);
}

NEXUS_TEST(lexicon_serialize_round_trip_preserves_learned) {
    Lexicon lexicon;
    lexicon.learn_word("glifo", PartOfSpeech::Noun, 0.4);
    lexicon.learn_word("ritual", PartOfSpeech::Adjective, 0.3);
    const std::string blob = lexicon.serialize_learned();

    Lexicon reloaded;
    reloaded.deserialize_learned(blob);
    CHECK(reloaded.lookup("glifo").learned);
    CHECK(reloaded.lookup("glifo").pos == PartOfSpeech::Noun);
    CHECK(reloaded.lookup("ritual").learned);
    CHECK_EQ(reloaded.learned_size(), static_cast<std::size_t>(2));
    // Seeds are still intact after deserialization.
    CHECK(reloaded.lookup("perro").pos == PartOfSpeech::Noun);
    CHECK(!reloaded.lookup("perro").learned);
}

NEXUS_TEST(semantic_engine_learn_unresolved_registers_syntactic_roles) {
    AtomStore store;
    SemanticEngine engine(store);
    // "artefacto" and "ritual" are not in the seed lexicon.
    const auto frame = engine.interpret("el glifo es un artefacto ritual");
    const std::size_t learned = engine.learn_unresolved(frame);
    // At least one word from the sentence must have been registered.
    CHECK_GT(learned, static_cast<std::size_t>(0));
    CHECK_GT(engine.learned_lexicon_size(), static_cast<std::size_t>(0));
}
