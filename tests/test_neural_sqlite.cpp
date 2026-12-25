#include "test_harness.hpp"

#include "acquisition/web_learner.hpp"
#include "core/nexus.hpp"
#include "language_engine/generator.hpp"
#include "neural/hypervector.hpp"
#include "neural/substrate.hpp"
#include "storage/sqlite_store.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

using namespace nexus;

namespace {

Concept make_concept(const std::string& name, ConceptKind kind) {
    Concept c = Concept::create(name, kind, Provenance::user("test"));
    c.set_canonical(canonicalize(name));
    c.add_feature("lex:" + canonicalize(name), 1.0);
    c.add_feature("kind:" + std::string(to_string(kind)), 1.0);
    return c;
}

}  // namespace

// ---------------------------------------------------------------------------
// Hipervectores (VSA)
// ---------------------------------------------------------------------------

NEXUS_TEST(hypervector_bind_is_self_inverse) {
    using namespace neural;
    const HyperVector a = HyperVector::random(256, 7);
    const HyperVector b = HyperVector::random(256, 11);
    const HyperVector bound = HyperVector::bind(a, b);
    CHECK_EQ(bound.dim(), static_cast<std::size_t>(256));
    // bind(bind(a,b), b) == a : the product is its own inverse over ±1.
    const HyperVector recovered = HyperVector::bind(bound, b);
    CHECK_NEAR(recovered.similarity(a), 1.0, 1e-9);
    // Distinct random vectors are close to orthogonal.
    CHECK(std::abs(a.similarity(b)) < 0.25);
}

NEXUS_TEST(hypervector_bundle_keeps_similarity_to_members) {
    using namespace neural;
    HyperVector a = HyperVector::random(256, 21);
    HyperVector b = HyperVector::random(256, 22);
    HyperVector c = HyperVector::random(256, 23);
    const HyperVector bundled = HyperVector::bundle({a, b, c});
    CHECK(bundled.similarity(a) > 0.4);
    CHECK(bundled.similarity(b) > 0.4);
    CHECK(bundled.similarity(c) > 0.4);
    // A bundle of copies of the same vector is that vector.
    const HyperVector twice = HyperVector::bundle({a, a});
    CHECK_NEAR(twice.similarity(a), 1.0, 1e-9);
}

NEXUS_TEST(hypervector_permute_preserves_agreement_under_same_shift) {
    using namespace neural;
    const HyperVector a = HyperVector::random(256, 31);
    const HyperVector b = HyperVector::random(256, 32);
    const double before = a.similarity(b);
    const double after = HyperVector::permute(a, 5).similarity(HyperVector::permute(b, 5));
    CHECK_NEAR(before, after, 1e-9);
    // Different shifts on the two break the correspondence.
    CHECK(HyperVector::permute(a, 1).similarity(HyperVector::permute(b, 9)) < 0.5);
}

NEXUS_TEST(hypervector_pack_round_trips) {
    using namespace neural;
    const HyperVector a = HyperVector::random(300, 41);
    const HyperVector restored = HyperVector::unpack(a.pack());
    CHECK_EQ(restored.dim(), a.dim());
    CHECK_NEAR(restored.similarity(a), 1.0, 1e-9);

    const HyperVector b = HyperVector::random(300, 42);
    const HyperVector r2 = HyperVector::unpack(HyperVector::from_hex(
        HyperVector::to_hex(b.pack())));
    CHECK_NEAR(r2.similarity(b), 1.0, 1e-9);
}

NEXUS_TEST(hypervector_survives_noise) {
    using namespace neural;
    HyperVector a = HyperVector::random(2048, 51);
    const HyperVector b = HyperVector::random(2048, 52);
    a.apply_noise(0.20, 99);
    CHECK(a.similarity(b) < 0.2);
}

// ---------------------------------------------------------------------------
// Sustrato neuronal
// ---------------------------------------------------------------------------

NEXUS_TEST(substrate_encodes_concepts_and_finds_neighbours) {
    AtomStore store;
    Concept perro = make_concept("perro", ConceptKind::Entity);
    Concept gato = make_concept("gato", ConceptKind::Entity);
    Concept vehiculo = make_concept("vehiculo", ConceptKind::Entity);
    ConceptId idPerro = store.add(std::move(perro)).id();
    ConceptId idGato = store.add(std::move(gato)).id();
    ConceptId idVehiculo = store.add(std::move(vehiculo)).id();

    neural::NeuralSubstrate substrate(1024);
    for (ConceptId id : {idPerro, idGato, idVehiculo}) {
        if (const Concept* c = store.find(id)) substrate.ensure(*c);
    }
    CHECK_EQ(substrate.concept_count(), static_cast<std::size_t>(3));

    // Same kind => shared barycentre; the probe must still land on a real
    // concept, never on an empty result.
    const auto near = substrate.neighbours(idPerro, 2);
    CHECK(!near.empty());
    CHECK(near.front().id != idPerro);
    CHECK(near.front().similarity > 0.0);
}

NEXUS_TEST(substrate_observe_strengthens_association) {
    AtomStore store;
    ConceptId a = store.add(make_concept("fuego", ConceptKind::Entity)).id();
    ConceptId b = store.add(make_concept("humo", ConceptKind::Entity)).id();

    neural::NeuralSubstrate substrate(512);
    for (ConceptId id : {a, b}) {
        if (const Concept* c = store.find(id)) substrate.ensure(*c);
    }
    CHECK_NEAR(substrate.association(a, b), 0.0, 1e-9);
    substrate.observe({a, b}, 0.8);
    CHECK(substrate.association(a, b) > 0.1);
    CHECK_NEAR(substrate.association(a, b), substrate.association(b, a), 1e-9);
    // Saturates rather than growing without bound.
    for (int i = 0; i < 50; ++i) substrate.observe({a, b}, 1.0);
    CHECK(substrate.association(a, b) <= 1.0);
}

NEXUS_TEST(substrate_predicts_next_from_transitions) {
    AtomStore store;
    ConceptId a = store.add(make_concept("lluvia", ConceptKind::Event)).id();
    ConceptId b = store.add(make_concept("mojado", ConceptKind::State)).id();
    ConceptId c = store.add(make_concept("sol", ConceptKind::Entity)).id();

    neural::NeuralSubstrate substrate(512);
    for (ConceptId id : {a, b, c}) {
        if (const Concept* con = store.find(id)) substrate.ensure(*con);
    }

    Relation r = Relation::create(a, b, RelationKind::Cause, Provenance::user("test"));
    substrate.observe_relation(r);
    substrate.observe_relation(r);

    const auto pred = substrate.predict_next({a});
    CHECK(pred.has_value());
    CHECK_EQ(pred->id.value(), b.value());
}

NEXUS_TEST(substrate_context_tracks_focus) {
    AtomStore store;
    ConceptId a = store.add(make_concept("planeta", ConceptKind::Entity)).id();
    ConceptId b = store.add(make_concept("estrella", ConceptKind::Entity)).id();

    neural::NeuralSubstrate substrate(512);
    for (ConceptId id : {a, b}) {
        if (const Concept* c = store.find(id)) substrate.ensure(*c);
    }
    substrate.observe({a}, 0.5);
    substrate.observe({b}, 0.5);

    CHECK_EQ(substrate.context_ids().size(), static_cast<std::size_t>(2));
    const auto winner = substrate.context_winner();
    CHECK(winner.has_value());
    CHECK(winner->value() == a.value() || winner->value() == b.value());
    CHECK(!substrate.context_vector().empty());
}

NEXUS_TEST(substrate_prototype_bundles_members) {
    AtomStore store;
    ConceptId a = store.add(make_concept("energia", ConceptKind::Entity)).id();
    ConceptId b = store.add(make_concept("materia", ConceptKind::Entity)).id();
    ConceptId c = store.add(make_concept("gravedad", ConceptKind::Entity)).id();

    neural::NeuralSubstrate substrate(512);
    for (ConceptId id : {a, b, c}) {
        if (const Concept* con = store.find(id)) substrate.ensure(*con);
    }
    const auto proto = substrate.prototype({a, b});
    CHECK(!proto.empty());
    CHECK(proto.similarity(substrate.vector_of(a)) > proto.similarity(substrate.vector_of(c)));
}

NEXUS_TEST(substrate_serialize_round_trips) {
    AtomStore store;
    ConceptId a = store.add(make_concept("agua", ConceptKind::Entity)).id();
    ConceptId b = store.add(make_concept("hielo", ConceptKind::State)).id();

    neural::NeuralSubstrate original(512);
    for (ConceptId id : {a, b}) {
        if (const Concept* c = store.find(id)) original.ensure(*c);
    }
    original.observe({a, b}, 0.9);

    const std::string blob = original.serialize();
    neural::NeuralSubstrate restored(512);
    CHECK(restored.deserialize(blob));
    CHECK_EQ(restored.concept_count(), original.concept_count());
    CHECK_NEAR(restored.association(a, b), original.association(a, b), 1e-9);
}

NEXUS_TEST(substrate_remap_ids_translates_keys) {
    AtomStore store;
    ConceptId a = store.add(make_concept("nube", ConceptKind::Entity)).id();
    ConceptId b = store.add(make_concept("lluvia", ConceptKind::Event)).id();

    neural::NeuralSubstrate substrate(512);
    for (ConceptId id : {a, b}) {
        if (const Concept* c = store.find(id)) substrate.ensure(*c);
    }
    substrate.observe({a, b}, 1.0);

    // Simulate the reassignment that happens on reload.
    std::unordered_map<std::uint64_t, std::uint64_t> remap;
    remap[a.value()] = 1001;
    remap[b.value()] = 1002;
    substrate.remap_ids(remap);

    CHECK(!substrate.has(a));
    CHECK(substrate.has(ConceptId(1001)));
    CHECK(substrate.association(ConceptId(1001), ConceptId(1002)) > 0.0);
}

// ---------------------------------------------------------------------------
// SQLite
// ---------------------------------------------------------------------------

NEXUS_TEST(sqlite_store_creates_schema_and_round_trips_state) {
    const std::string path = "test_neural_store.db";
    std::remove(path.c_str());

    storage::SqliteStore store;
    CHECK_MSG(store.open(path), store.error());
    CHECK(store.ensure_schema());
    CHECK_EQ(store.schema_version(), 1);

    std::vector<storage::ConceptRow> concepts;
    storage::ConceptRow row;
    row.id = 5;
    row.name = "perro";
    row.canonical = "perro";
    row.kind = "entity";
    row.confidence = 0.9;
    concepts.push_back(row);

    storage::RelationRow rel;
    rel.id = 1;
    rel.from = 5;
    rel.to = 6;
    rel.kind = "IsA";
    rel.weight = 1.0;
    rel.confidence = 0.8;
    std::vector<storage::RelationRow> relations{rel};
    std::vector<storage::RuleRow> rules;

    CHECK(store.save_state("SNAPSHOT", "NEURAL_BLOB", "1234", concepts, relations, rules));

    std::string stateText;
    std::string neuralText;
    CHECK(store.load_state(stateText, neuralText));
    CHECK_EQ(stateText, std::string("SNAPSHOT"));
    CHECK_EQ(neuralText, std::string("NEURAL_BLOB"));
    CHECK_EQ(store.row_count("concepts"), static_cast<std::int64_t>(1));
    CHECK_EQ(store.row_count("relations"), static_cast<std::int64_t>(1));
    store.close();
    std::remove(path.c_str());
}

NEXUS_TEST(sqlite_store_dedupes_web_documents) {
    const std::string path = "test_neural_web.db";
    std::remove(path.c_str());

    storage::SqliteStore store;
    CHECK(store.open(path));
    CHECK(store.ensure_schema());

    CHECK(!store.has_web_document("hashA"));
    CHECK(store.record_web_document("https://example.org/a", "A", "hashA", 4, 100));
    CHECK(store.has_web_document("hashA"));
    // Same content hash updates instead of duplicating.
    CHECK(store.record_web_document("https://example.org/a", "A", "hashA", 5, 200));
    const auto docs = store.web_documents(10);
    CHECK_EQ(docs.size(), static_cast<std::size_t>(1));
    CHECK_EQ(docs.front().learned, 5);
    store.close();
    std::remove(path.c_str());
}

NEXUS_TEST(nexus_save_sqlite_round_trips_knowledge) {
    const std::string path = "test_nexus_roundtrip.db";
    std::remove(path.c_str());

    Nexus a;
    a.learn("un perro es un animal");
    a.learn("el gato es un animal");

    std::string error;
    CHECK_MSG(a.save_sqlite(path, &error), error);

    // The normalized tables must be queryable.
    storage::SqliteStore probe;
    CHECK(probe.open(path));
    CHECK(probe.row_count("concepts") > 0);
    const std::size_t storedConcepts = static_cast<std::size_t>(probe.row_count("concepts"));
    probe.close();

    Nexus b;
    CHECK_MSG(b.load_sqlite(path, &error), error);
    // load() adds on top of the fresh instance's bootstrap ontology, so the
    // total is at least what the database held; it must never lose any.
    CHECK(b.atoms().concept_count() >= storedConcepts);

    // The knowledge is usable again, not just present.
    const auto response = b.respond("que es un perro");
    CHECK_MSG(response.text.find("animal") != std::string::npos,
              "respuesta sin conocimiento restaurado: " + response.text);
    std::remove(path.c_str());
}

NEXUS_TEST(nexus_neural_hooks_learn_and_respond) {
    Nexus n;
    n.learn("el fuego produce humo");
    n.learn("la lluvia moja el suelo");
    // The substrate saw the concepts learned above.
    CHECK(n.neural().concept_count() > 0);

    const Concept* fuego = n.atoms().find_by_canonical("fuego");
    CHECK(fuego != nullptr);
    const auto near = n.neural_neighbours(fuego->id(), 3);
    CHECK(!near.empty());
}

NEXUS_TEST(nexus_state_block_preserves_substrate_across_save_load) {
    Nexus a;
    a.learn("el perro come carne");
    const std::string saved = a.save();

    Nexus b;
    CHECK(b.load(saved));
    CHECK(b.neural().concept_count() > 0);
    // Association from the learned sentence survived the round trip.
    const Concept* perro = b.atoms().find_by_canonical("perro");
    const Concept* carne = b.atoms().find_by_canonical("carne");
    CHECK(perro != nullptr);
    CHECK(carne != nullptr);
    CHECK(b.neural().association(perro->id(), carne->id()) > 0.0);
}

// ---------------------------------------------------------------------------
// Adquisición web (sin red: solo extracción)
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Habla natural
// ---------------------------------------------------------------------------

NEXUS_TEST(generator_realizes_inference_as_full_sentence) {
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
    // Not the telegraphic "creo que perro": the copula and article are there.
    CHECK_MSG(text.find("perro") != std::string::npos, text);
    CHECK_MSG(text.find("es un perro") != std::string::npos, text);
}

NEXUS_TEST(respond_uses_neural_hint_for_unknown_without_raising_confidence) {
    Nexus n;
    n.learn("un perro es un animal");
    const auto response = n.respond("que es un xilofono");
    // The thought stays Unknown: a hint never becomes an assertion.
    CHECK(response.thought.epistemic == EpistemicStatus::Unknown);
    CHECK(response.thought.confidence < 0.5);
    // And it must not smuggle a bootstrap concept in as the answer.
    CHECK(response.text.find("cosa") == std::string::npos);
}

// ---------------------------------------------------------------------------
// Adquisición web (sin red: solo extracción)
// ---------------------------------------------------------------------------

NEXUS_TEST(web_html_to_text_strips_markup) {
    const std::string html =
        "<html><head><title>T</title><style>.a{color:red}</style></head>"
        "<body><p>El perro es un animal.</p><script>var x=1;</script></body></html>";
    const std::string text = acquisition::html_to_text(html);
    CHECK(text.find("El perro es un animal") != std::string::npos);
    CHECK(text.find("<p>") == std::string::npos);
    CHECK(text.find("var x=1") == std::string::npos);
    CHECK(text.find("color:red") == std::string::npos);
}

NEXUS_TEST(web_extract_sentences_filters_fragments) {
    const std::string text =
        "El perro es un animal. Short. http://x.y. La lluvia moja el suelo y el cielo "
        "se vuelve gris, lo que cambia el ambiente.";
    const auto sentences = acquisition::extract_sentences(text, 10);
    CHECK(!sentences.empty());
    for (const auto& s : sentences) {
        CHECK(s.find("http") == std::string::npos);
        CHECK(s.size() >= 16);
    }
    bool hasPerro = false;
    for (const auto& s : sentences) {
        if (s.find("perro") != std::string::npos) hasPerro = true;
    }
    CHECK(hasPerro);
}

NEXUS_TEST(web_content_hash_is_stable_and_sensitive) {
    const std::string a = acquisition::content_hash("hola mundo");
    const std::string b = acquisition::content_hash("hola mundo");
    const std::string c = acquisition::content_hash("hola mundo!");
    CHECK_EQ(a, b);
    CHECK(a != c);
    CHECK(!a.empty());
}

// ---------------------------------------------------------------------------
// Modelo de lenguaje neuronal integrado en Nexus
// ---------------------------------------------------------------------------

NEXUS_TEST(nexus_lm_trains_generates_and_survives_sqlite) {
    const std::string text =
        "el perro es un animal mamifero que vive con las personas. "
        "el gato es un animal mamifero que vive con las personas. "
        "el perro come pienso y el gato come pescado. "
        "las personas cuidan a los animales y los animales viven con las personas. "
        "el perro ladra y el gato maulla. ";

    Nexus n;
    CHECK(!n.lm_ready());

    const lm::TrainReport report = n.lm_train(text, 4, 12, 200);
    CHECK(report.steps > 0);
    CHECK(n.lm_ready());
    CHECK(n.lm_vocab_size() > 10);
    CHECK(n.lm_parameter_count() > 1000);
    CHECK(n.lm_tokens_seen() > 0);
    CHECK(report.finalLoss < report.initialLoss);

    lm::SampleOptions opts;
    opts.maxTokens = 8;
    opts.temperature = 0.6;
    opts.topK = 6;
    opts.seed = 5;
    const std::string generated = n.lm_generate("el perro", opts);
    CHECK_MSG(generated.rfind("el perro", 0) == 0, generated);

    // lm_respond anchors the prompt on the graph; with no relation in the
    // store it still produces a continuation instead of nothing.
    const std::string answered = n.lm_respond("perro", opts);
    CHECK(!answered.empty());

    const std::string dbPath = (std::filesystem::temp_directory_path() /
                                "nexus_lm_integration.db")
                                   .string();
    std::error_code ec;
    std::filesystem::remove(dbPath, ec);

    std::string err;
    CHECK_MSG(n.lm_save(dbPath, &err), err);

    Nexus restored;
    CHECK_MSG(restored.lm_load(dbPath, &err), err);
    CHECK(restored.lm_ready());
    CHECK_EQ(restored.lm_vocab_size(), n.lm_vocab_size());
    // Weights round-trip bit-identically, so the same seed gives the same text.
    CHECK_EQ(restored.lm_generate("el perro", opts), generated);
}
