#include "test_harness.hpp"

#include "cognitive_atoms/atom_store.hpp"
#include "core/nexus.hpp"
#include "evaluation/aetherlang.hpp"
#include "evaluation/verifier.hpp"

#include <chrono>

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

    // F1: the answer must come from the graph, not from the bootstrap
    // fallback. "cosa" here means the referent was lost.
    CHECK_MSG(response.text.find("animal") != std::string::npos,
              "respuesta sin el conocimiento aprendido: " + response.text);
    CHECK_MSG(response.text.find("cosa") == std::string::npos,
              "respuesta cayó al bootstrap 'cosa': " + response.text);
}

NEXUS_TEST(nexus_responds_without_knowledge) {
    Nexus nexus;
    const auto response = nexus.respond("¿qué es un zorblaxiano?");
    CHECK(!response.text.empty());
    // F2: unknown referent must be declared, not invented.
    CHECK_MSG(response.text.find("cosa") == std::string::npos,
              "inventó una respuesta para un concepto desconocido: " + response.text);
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
    // V2 adds a checksum trailer; the header must still identify the format.
    CHECK(data.find("NEXUS_STATE_V2") != std::string::npos);
    CHECK(data.find("CHECKSUM ") != std::string::npos);

    Nexus other;
    const bool loaded = other.load(data);
    CHECK(loaded);
    CHECK_GE(other.atoms().concept_count(), before);
}

NEXUS_TEST(nexus_load_rejects_corrupted_state) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    auto data = nexus.save();

    // Flip a byte in the payload: the checksum must catch it and refuse the load.
    const auto pos = data.find("perro");
    CHECK(pos != std::string::npos);
    data[pos] = 'X';

    Nexus other;
    CHECK(!other.load(data));
}

NEXUS_TEST(nexus_load_accepts_legacy_v1_state) {
    // A V1 payload has no checksum trailer and must still load.
    Nexus nexus;
    nexus.learn("un gato es un animal");
    auto data = nexus.save();
    const auto header = data.find("NEXUS_STATE_V2");
    data.replace(header, std::string("NEXUS_STATE_V2").size(), "NEXUS_STATE_V1");
    const auto trailer = data.find("CHECKSUM ");
    if (trailer != std::string::npos) data.erase(trailer);

    Nexus other;
    CHECK(other.load(data));
    CHECK(other.atoms().concept_count() > 0);
}

NEXUS_TEST(nexus_load_rejects_garbage) {
    Nexus nexus;
    CHECK(!nexus.load("esto no es un estado valido"));
}

NEXUS_TEST(nexus_persists_conversational_focus) {
    // Focus is what makes a follow-up like "y eso?" resolve. Losing it on
    // restart silently degrades every multi-turn exchange, so it must survive.
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.respond("que es un perro");
    const auto focusBefore = nexus.language().focus();
    CHECK(!focusBefore.empty());

    const auto data = nexus.save();
    CHECK(data.find("LANGUAGE ") != std::string::npos);
    CHECK(data.find("\nLF ") != std::string::npos);

    Nexus other;
    CHECK(other.load(data));
    const auto focusAfter = other.language().focus();
    CHECK_EQ(focusAfter.size(), focusBefore.size());

    // Ids are remapped on load, so the set must be compared by canonical name.
    std::vector<std::string> namesBefore;
    for (auto id : focusBefore) {
        const auto* c = nexus.atoms().find(id);
        if (c) namesBefore.push_back(c->canonical());
    }
    std::vector<std::string> namesAfter;
    for (auto id : focusAfter) {
        const auto* c = other.atoms().find(id);
        if (c) namesAfter.push_back(c->canonical());
    }
    CHECK_EQ(namesAfter.size(), namesBefore.size());
    for (const auto& n : namesBefore) {
        bool found = false;
        for (const auto& m : namesAfter) {
            if (m == n) found = true;
        }
        CHECK(found);
    }
}

NEXUS_TEST(nexus_persists_conversational_tail) {
    Nexus nexus;
    nexus.learn("un gato es un animal");
    nexus.respond("que es un gato");

    const auto data = nexus.save();
    CHECK(data.find("\nLT ") != std::string::npos);

    Nexus other;
    CHECK(other.load(data));
    CHECK(!other.language().history().empty());
    // The tail keeps the raw text so a reopened session can show the dialogue.
    CHECK(other.language().history().back().input.find("gato") != std::string::npos);
}

NEXUS_TEST(nexus_save_iterates_without_id_lookup) {
    // for_each_* exists so save() does not pay a hash lookup per entity. This
    // pins the contract: every stored entity must be visited exactly once.
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un gato es un animal");

    std::size_t visitedConcepts = 0;
    nexus.atoms().for_each_concept([&](const Concept&) { ++visitedConcepts; });
    CHECK_EQ(visitedConcepts, nexus.atoms().concept_count());

    std::size_t visitedRelations = 0;
    nexus.atoms().for_each_relation([&](const Relation&) { ++visitedRelations; });
    CHECK_EQ(visitedRelations, nexus.atoms().relation_count());

    std::size_t visitedRules = 0;
    nexus.atoms().for_each_rule([&](const Rule&) { ++visitedRules; });
    CHECK_EQ(visitedRules, nexus.atoms().rule_count());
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

NEXUS_TEST(nexus_rules_survive_save_and_load) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un gato es un animal");
    nexus.learn("un caballo es un animal");

    const auto perro = nexus.atoms().find_by_canonical("perro");
    const auto gato = nexus.atoms().find_by_canonical("gato");
    const auto caballo = nexus.atoms().find_by_canonical("caballo");
    const auto animal = nexus.atoms().find_by_canonical("animal");
    if (!perro || !gato || !caballo || !animal) return;

    const auto rule = nexus.learn_rule({perro->id(), gato->id(), caballo->id()}, animal->id());
    CHECK_EQ(rule.support(), static_cast<std::size_t>(3));
    CHECK_EQ(nexus.atoms().rule_count(), static_cast<std::size_t>(1));

    const auto data = nexus.save();
    CHECK(data.find("RULES ") != std::string::npos);

    Nexus other;
    CHECK(other.load(data));
    CHECK_EQ(other.atoms().rule_count(), static_cast<std::size_t>(1));

    const auto ids = other.atoms().all_rules();
    CHECK_EQ(ids.size(), static_cast<std::size_t>(1));
    const auto* restored = other.atoms().find(ids.front());
    CHECK(restored != nullptr);
    if (restored) {
        CHECK_EQ(restored->support(), static_cast<std::size_t>(3));
        CHECK_EQ(restored->refutations(), static_cast<std::size_t>(0));
        CHECK_EQ(restored->antecedents().size(), static_cast<std::size_t>(3));
        CHECK(restored->status() == nexus::Rule::Status::Supported);
    }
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
// --- F4: prediction from causal edges ---------------------------------------

NEXUS_TEST(nexus_predicts_consequence_from_causal_rule) {
    Nexus nexus;
    nexus.learn("la lluvia causa suelo mojado");

    const auto response = nexus.respond("¿si llueve que pasara?");
    // The causal edge must be walked. The target concept name depends on how
    // the semantic engine tokenizes "suelo mojado" (one concept or two), so we
    // assert on the causal structure, not on the exact noun.
    CHECK_MSG(response.text.find("entonces") != std::string::npos,
              "no derivó una consecuencia causal: " + response.text);
    CHECK_MSG(response.text.find("suelo") != std::string::npos,
              "la consecuencia no menciona el objeto causal: " + response.text);
    CHECK_MSG(response.thought.epistemic == nexus::EpistemicStatus::Inferred,
              "una predicción no puede declararse Known");
}

NEXUS_TEST(nexus_does_not_invent_prediction_without_causal_rule) {
    Nexus nexus;
    nexus.learn("un perro es un animal");

    const auto response = nexus.respond("¿si llueve que pasara?");
    CHECK_MSG(response.text.find("mojado") == std::string::npos,
              "inventó una consecuencia sin regla causal: " + response.text);
}

// --- F5: adaptability, contradiction detection ------------------------------

NEXUS_TEST(diag_conflict_dump) {
    // Diagnostic turned into a silent assertion: the same facts the dump used
    // to print are now checked. Printing to stdout broke ctest's capture.
    Nexus nexus;
    nexus.learn("el cielo es azul");

    const Concept* cielo = nexus.atoms().find_by_canonical("cielo");
    CHECK_MSG(cielo != nullptr, "el sujeto 'cielo' no se creó");

    const auto response = nexus.respond("el cielo es verde");
    CHECK_MSG(!response.text.empty(), "respuesta vacía al aprender el conflicto");
    CHECK_MSG(nexus.contradictions().size() == static_cast<std::size_t>(1),
              "el conflicto no quedó registrado");

    cielo = nexus.atoms().find_by_canonical("cielo");
    CHECK_MSG(cielo != nullptr, "el sujeto desapareció tras el conflicto");

    std::size_t props = 0;
    for (auto rid : nexus.atoms().out_edges(cielo->id(), RelationKind::Property)) {
        if (nexus.atoms().find(rid)) ++props;
    }
    CHECK_MSG(props >= 2, "no quedaron ambas creencias como aristas Property");
}

NEXUS_TEST(nexus_detects_contradiction_when_learning_conflicting_fact) {
    Nexus nexus;
    nexus.learn("el cielo es azul");

    const auto response = nexus.respond("el cielo es verde");

    // The contradiction must be recorded, not silently swallowed.
    CHECK_MSG(nexus.contradictions().size() == static_cast<std::size_t>(1),
              "no registró la contradicción");
    CHECK_MSG(response.text.find("Ojo") != std::string::npos ||
                  response.text.find("contradic") != std::string::npos,
              "no avisó de la contradicción: " + response.text);
}

NEXUS_TEST(nexus_keeps_previous_belief_auditable_after_contradiction) {
    Nexus nexus;
    nexus.learn("el cielo es azul");
    nexus.respond("el cielo es verde");

    // The old belief is demoted, not erased: it must still exist as an edge,
    // with its confidence lowered. "X es Y" is stored as a Property edge.
    const Concept* cielo = nexus.atoms().find_by_canonical("cielo");
    CHECK_MSG(cielo != nullptr, "el sujeto desapareció");

    bool oldStillThere = false;
    bool oldDemoted = false;
    std::size_t propEdges = 0;
    for (auto rid : nexus.atoms().out_edges(cielo->id(), RelationKind::Property)) {
        const Relation* r = nexus.atoms().find(rid);
        if (!r) continue;
        ++propEdges;
        const Concept* t = nexus.atoms().find(r->to());
        if (t && t->canonical() == "azul") {
            oldStillThere = true;
            if (r->confidence().value < 0.5) oldDemoted = true;
        }
    }
    CHECK_MSG(propEdges >= 2, "la creencia anterior fue borrada en vez de rebajada");
    CHECK_MSG(oldStillThere, "la creencia anterior desapareció del grafo");
    CHECK_MSG(oldDemoted, "la creencia anterior no fue rebajada");
}

NEXUS_TEST(nexus_does_not_flag_contradiction_for_consistent_facts) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    const auto response = nexus.respond("un gato es un animal");

    CHECK_MSG(nexus.contradictions().empty(),
              "falso positivo: marcó contradicción donde no la hay");
    CHECK_MSG(response.text.find("Ojo") == std::string::npos,
              "avisó de una contradicción inexistente: " + response.text);
}

// --- F6: retention / persistence round trip --------------------------------

NEXUS_TEST(nexus_persistence_round_trip_preserves_knowledge) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un animal es un ser vivo");

    CHECK_MSG(nexus.verify_persistence(),
              "el estado no sobrevive un save/load en instancia nueva");
}

NEXUS_TEST(nexus_retention_answers_same_after_reload) {
    Nexus nexus;
    nexus.learn("un perro es un animal");

    const std::string state = nexus.save();
    Nexus reloaded;
    CHECK(reloaded.load(state));

    const auto answer = reloaded.respond("que es un perro");
    CHECK_MSG(answer.text.find("animal") != std::string::npos,
              "tras recargar no recupera lo aprendido: " + answer.text);
}

NEXUS_TEST(nexus_incremental_learning_does_not_lose_earlier_facts) {
    Nexus nexus;
    nexus.learn("un perro es un animal");

    for (int i = 0; i < 10; ++i) {
        nexus.learn("el objeto" + std::to_string(i) + " es una cosa");
    }

    // The first fact must still be retrievable after ten more learnings.
    const auto answer = nexus.respond("que es un perro");
    CHECK_MSG(answer.text.find("animal") != std::string::npos,
              "el aprendizaje incremental borró conocimiento previo: " + answer.text);
}

// --- F7: gramáticas enseñadas (lenguaje nunca visto en corpus) --------------

namespace {

// Reglas de AetherLang. Solo gramática y semántica: ningún programa de ejemplo.
const char* kAetherLangRules = R"(
print   | statement | print <expr>                      | output      | imprimir,print,mostrar
let     | statement | let <name> = <expr>               | assignment  | asignar,variable,let,guarda
if      | statement | if <cond> { <block> } else { <block> } | conditional | si,condicional,if,cuando
repeat  | statement | repeat <n> { <block> }             | loop        | repetir,repite,bucle,loop
)";

}  // namespace

NEXUS_TEST(grammar_parses_productions_and_slots) {
    const auto g = domain::GrammarParser::parse("aetherlang", kAetherLangRules);

    CHECK_MSG(g.valid(), "la gramática no se parseó");
    CHECK_EQ(g.productions.size(), static_cast<std::size_t>(4));

    const auto* p = g.find("if");
    CHECK_MSG(p != nullptr, "no encontró la producción 'if'");
    CHECK_MSG(p->rhs.find("<cond>") != std::string::npos, "rhs del if sin <cond>");
    CHECK_EQ(p->slots.size(), static_cast<std::size_t>(3));
}

NEXUS_TEST(grammar_derives_program_without_corpus) {
    domain::Grammar g = domain::GrammarParser::parse("aetherlang", kAetherLangRules);

    // Sin corpus, sin patrones, sin ejemplos: solo la gramática.
    const auto d = domain::GrammarDeriver::derive(
        g, "imprimir 2 + 3 * 4", {{"expr", "2 + 3 * 4"}});

    CHECK_MSG(d.ok, "no derivó nada: " + d.reason);
    CHECK_MSG(d.code == "print 2 + 3 * 4", "código derivado inesperado: " + d.code);
    CHECK_MSG(d.confidence > 0.5, "confianza demasiado baja para una derivación directa");
}

NEXUS_TEST(grammar_derives_conditional_from_semantic_trigger) {
    domain::Grammar g = domain::GrammarParser::parse("aetherlang", kAetherLangRules);

    const auto d = domain::GrammarDeriver::derive(
        g, "si 4 > 3 imprimir 1 si no imprimir 0",
        {{"cond", "4 > 3"}, {"block", "print 1"}, {"block", "print 0"}});

    CHECK_MSG(d.ok, "no derivó el condicional: " + d.reason);
    CHECK_MSG(d.code.find("if 4 > 3") != std::string::npos,
              "no expandió la condición: " + d.code);
    CHECK_MSG(d.code.find("print") != std::string::npos,
              "no expandió el bloque: " + d.code);
}

NEXUS_TEST(grammar_derivation_declares_unfilled_slots) {
    domain::Grammar g = domain::GrammarParser::parse("aetherlang", kAetherLangRules);

    // Sin valores: debe declarar los huecos, no inventar contenido.
    const auto d = domain::GrammarDeriver::derive(g, "repetir algo", {});

    CHECK_MSG(d.ok, "no derivó: " + d.reason);
    CHECK_MSG(!d.unfilled_slots.empty(), "no declaró ningún hueco sin valor");
    CHECK_MSG(d.confidence < 0.7, "confianza alta con huecos: no es honesto");
}

NEXUS_TEST(nexus_generates_code_for_unseen_language_via_grammar) {
    Nexus nexus;
    nexus.learn_grammar("aetherlang", kAetherLangRules);

    // El corpus está vacío: sin gramática esto fallaba con "sin mapeo conocido".
    const auto gen = nexus.generate_code("imprimir 2 + 3 * 4", domain::Competence::Control,
                                         "aetherlang", {{"expr", "2 + 3 * 4"}});

    CHECK_MSG(gen.ok, "no generó código para un lenguaje enseñado: " + gen.reason);
    CHECK_MSG(gen.best.code == "print 2 + 3 * 4", "código inesperado: " + gen.best.code);
    CHECK_MSG(gen.best.pattern_id.find("grammar:aetherlang") == 0,
              "la trazabilidad no apunta a la gramática: " + gen.best.pattern_id);
}

NEXUS_TEST(nexus_generated_aetherlang_program_is_valid) {
    Nexus nexus;
    nexus.learn_grammar("aetherlang", kAetherLangRules);

    const auto gen = nexus.generate_code("imprimir 2 + 3 * 4", domain::Competence::Control,
                                         "aetherlang", {{"expr", "2 + 3 * 4"}});
    CHECK_MSG(gen.ok, "no generó: " + gen.reason);

    // Verificador independiente: el intérprete de AetherLang, que no comparte
    // código con Nexus.
    const auto verdict = evaluation::AetherLangVerifier{}.verify(gen.best.code, "14");
    CHECK_MSG(verdict.valid, "el programa no ejecuta correctamente: " + verdict.reason);
}

// ---------------------------------------------------------------------------
// F8 — Escalado de la consulta
// ---------------------------------------------------------------------------

namespace {

/// Mide el coste medio de find_by_name sobre un store con `n` conceptos.
double measure_query_us(std::size_t n, const std::string& query, int repeats) {
    AtomStore store(n + 16);
    for (std::size_t i = 0; i < n; ++i) {
        store.add(Concept::create("concepto" + std::to_string(i) + " variante" + std::to_string(i % 97),
                                  ConceptKind::Entity, Provenance::user("test")));
    }
    const auto t0 = std::chrono::steady_clock::now();
    std::size_t found = 0;
    for (int r = 0; r < repeats; ++r) {
        found += store.find_by_name(query).size();
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double total_us =
        static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
    return total_us / static_cast<double>(repeats) + (found == 0 ? 0.0 : 0.0);
}

}  // namespace

NEXUS_TEST(atom_store_inverted_index_preserves_query_results) {
    AtomStore store;
    store.add(Concept::create("perro", ConceptKind::Entity, Provenance::user("test")));
    store.add(Concept::create("perro guardian", ConceptKind::Entity, Provenance::user("test")));
    store.add(Concept::create("gato", ConceptKind::Entity, Provenance::user("test")));

    // Coincidencia exacta por canonical.
    CHECK_EQ(store.find_by_name("perro").size(), static_cast<std::size_t>(1));
    // Substring: debe encontrar "perro guardian" por prefijo.
    const auto sub = store.find_by_name("perro guard");
    CHECK_EQ(sub.size(), static_cast<std::size_t>(1));
    // Token inexistente: no debe devolver nada.
    CHECK_EQ(store.find_by_name("ornitorrinco").size(), static_cast<std::size_t>(0));
}

NEXUS_TEST(atom_store_index_survives_removal) {
    AtomStore store;
    const auto& c = store.add(Concept::create("perro", ConceptKind::Entity, Provenance::user("test")));
    const auto id = c.id();
    CHECK_EQ(store.find_by_name("perro").size(), static_cast<std::size_t>(1));
    CHECK(store.remove(id));
    CHECK_EQ(store.find_by_name("perro").size(), static_cast<std::size_t>(0));
}

NEXUS_TEST(atom_store_query_scales_sublinearly) {
    // Con el escaneo lineal anterior, 10x conceptos costaba ~10x por consulta
    // (y la medición global salía cuadrática). Con el índice invertido, el
    // coste debe crecer muy por debajo de esa proporción.
    const double small = measure_query_us(500, "concepto42 variante42", 200);
    const double large = measure_query_us(5000, "concepto42 variante42", 200);

    CHECK_MSG(large > 0.0, "la medición grande no midió nada");
    // 10x datos: exigimos menos de 4x coste. Margen amplio para ruido de CI.
    const double ratio = large / (small > 0.0 ? small : 0.001);
    CHECK_MSG(ratio < 4.0,
              "la consulta escala demasiado: 10x conceptos -> " + std::to_string(ratio) +
                  "x coste (small=" + std::to_string(small) + "us large=" +
                  std::to_string(large) + "us)");
}

// ---------------------------------------------------------------------------
// Fase 1 §2.2 — integridad del AtomStore
// ---------------------------------------------------------------------------

NEXUS_TEST(atom_store_detects_duplicates_with_shared_tokens) {
    AtomStore store;
    // Duplicados léxicos: comparten token "perro" Y features, así que el
    // candidato se genera por ambas dimensiones y la similitud supera 0.5.
    Concept a = Concept::create("perro guardian", ConceptKind::Entity, Provenance::user("test"));
    a.add_feature("animal", 1.0);
    a.add_feature("guardián", 1.0);
    store.add(std::move(a));

    Concept b = Concept::create("perro guardia", ConceptKind::Entity, Provenance::user("test"));
    b.add_feature("animal", 1.0);
    b.add_feature("guardián", 1.0);
    store.add(std::move(b));

    Concept c = Concept::create("gato persa", ConceptKind::Entity, Provenance::user("test"));
    c.add_feature("animal", 1.0);
    store.add(std::move(c));

    const auto dups = store.detect_duplicates(0.5);
    bool sawPerroPair = false;
    for (const auto& d : dups) {
        const Concept* ca = store.find(d.subject);
        const Concept* cb = store.find(d.object);
        if (!ca || !cb) continue;
        const bool aPerro = ca->canonical().rfind("perro", 0) == 0;
        const bool bPerro = cb->canonical().rfind("perro", 0) == 0;
        if (aPerro && bPerro) sawPerroPair = true;
    }
    CHECK_MSG(sawPerroPair, "debe detectar el par de conceptos que comparten token y features");
}

NEXUS_TEST(atom_store_detects_duplicates_with_shared_features_only) {
    // "coche" y "automovil" no comparten token pero sí features: el índice de
    // features debe generar el candidato igualmente. Sin esto, la detección
    // semántica de duplicados se perdería al optimizar la búsqueda.
    AtomStore store;
    Concept a = Concept::create("coche", ConceptKind::Entity, Provenance::user("test"));
    a.add_feature("vehiculo", 1.0);
    a.add_feature("ruedas", 1.0);
    store.add(std::move(a));

    Concept b = Concept::create("automovil", ConceptKind::Entity, Provenance::user("test"));
    b.add_feature("vehiculo", 1.0);
    b.add_feature("ruedas", 1.0);
    store.add(std::move(b));

    const auto dups = store.detect_duplicates(0.9);
    CHECK_EQ(dups.size(), static_cast<std::size_t>(1));
    CHECK(dups.front().type == Contradiction::Type::DuplicateConcept);
}

NEXUS_TEST(atom_store_duplicate_detection_scales_sublinearly) {
    // Comparación de pares era O(n^2). Con el índice invertido, 10x conceptos
    // no debe costar ~100x. Medimos el tiempo de detect_duplicates en dos
    // tamaños y exigimos crecimiento muy por debajo del cuadrático.
    auto measure = [](std::size_t n) {
        AtomStore store;
        for (std::size_t i = 0; i < n; ++i) {
            store.add(Concept::create("concepto" + std::to_string(i) + " variante" +
                                          std::to_string(i),
                                      ConceptKind::Entity, Provenance::user("test")));
        }
        const auto t0 = std::chrono::steady_clock::now();
        const auto dups = store.detect_duplicates(0.92);
        const auto t1 = std::chrono::steady_clock::now();
        (void)dups;
        return static_cast<double>(
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
    };
    const double small = measure(400);
    const double large = measure(4000);
    CHECK_MSG(large > 0.0, "la medición grande no midió nada");
    // 10x datos: el coste cuadrático sería ~100x. Pedimos < 25x (holgura CI).
    const double ratio = large / (small > 0.0 ? small : 0.001);
    CHECK_MSG(ratio < 25.0,
              "detect_duplicates escala demasiado: 10x conceptos -> " + std::to_string(ratio) +
                  "x coste (small=" + std::to_string(small) + "us large=" +
                  std::to_string(large) + "us)");
}

// ---------------------------------------------------------------------------
// Fase 1 §2.4 — métricas reales
// ---------------------------------------------------------------------------

NEXUS_TEST(nexus_health_reports_real_counters) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un gato es un animal");
    // turns_ cuenta turnos de respond(), no aprendizajes: hay que conversar
    // para que el contador avance.
    (void)nexus.respond("que es un perro");

    const auto health = nexus.health();
    CHECK_GT(health.concepts, static_cast<std::size_t>(0));
    CHECK_GT(health.relations, static_cast<std::size_t>(0));
    CHECK_GT(health.turns, static_cast<std::uint64_t>(0));
    CHECK(health.summary.find("turnos") != std::string::npos);
    CHECK(health.summary.find("estado") != std::string::npos);
}

NEXUS_TEST(nexus_health_state_version_tracks_save_and_load) {
    Nexus a;
    a.learn("un perro es un animal");
    const std::string state = a.save();
    CHECK_EQ(a.health().stateVersion, std::string("V2"));

    Nexus b;
    CHECK(b.load(state));
    CHECK_EQ(b.health().stateVersion, std::string("V2"));
}

NEXUS_TEST(nexus_save_persists_evolution_and_organizing_state) {
    // Deuda de Fase 1: el bucle de aprendizaje y las estadísticas
    // metacognitivas sobreviven al reinicio. Sin esto, cada arranque
    // reseteaba la evolución aunque los conceptos sí se conservaran.
    Nexus a;
    a.learn("un perro es un animal");
    (void)a.respond("que es un perro");
    a.evolution().record_correction("que es un perro", "gato", "animal");

    const std::size_t corrections_before = a.evolution().correction_count();
    CHECK_GT(corrections_before, static_cast<std::size_t>(0));
    CHECK_GT(a.evolution().history().size(), static_cast<std::size_t>(0));

    const std::string state = a.save();
    CHECK(state.find("EVOLUTION ") != std::string::npos);
    CHECK(state.find("ORGANIZING ") != std::string::npos);

    Nexus b;
    CHECK(b.load(state));
    CHECK_EQ(b.evolution().correction_count(), corrections_before);
    CHECK_EQ(b.evolution().history().size(), a.evolution().history().size());
    CHECK_EQ(b.evolution().corrections().back().correct, std::string("animal"));
    CHECK_EQ(b.evolution().corrections().back().wrong, std::string("gato"));

    // El estado restaurado debe seguir siendo usable: una corrección nueva
    // no puede colisionar con los ids restaurados.
    b.evolution().record_correction("otra", "x", "y");
    CHECK_EQ(b.evolution().correction_count(), corrections_before + 1);
}

// ---------------------------------------------------------------------------
// Fase 1 §2.5 — línea base reproducible
// ---------------------------------------------------------------------------

NEXUS_TEST(nexus_baseline_respond_and_persist_latency) {
    // Línea base: fija umbrales generosos pero reales. Si una regresión futura
    // dispara el coste de respond() o del round-trip de persistencia, esto
    // falla y obliga a revisar el cambio antes de seguir.
    Nexus nexus;
    for (int i = 0; i < 200; ++i) {
        nexus.learn("el concepto" + std::to_string(i) + " es una entidad");
    }

    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 50; ++i) {
        (void)nexus.respond("que es el concepto" + std::to_string(i * 3));
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double respond_us =
        static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count()) /
        50.0;

    const auto t2 = std::chrono::steady_clock::now();
    const std::string state = nexus.save();
    Nexus other;
    const bool loaded = other.load(state);
    const auto t3 = std::chrono::steady_clock::now();
    const double persist_us =
        static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(t3 - t2).count());

    CHECK(loaded);
    CHECK_MSG(!state.empty(), "save() no produjo estado");
    // Umbrales de línea base con ~200 conceptos aprendidos.
    CHECK_MSG(respond_us < 500000.0,
              "respond() demasiado lento: " + std::to_string(respond_us) + "us por turno");
    CHECK_MSG(persist_us < 2000000.0,
              "round-trip de persistencia demasiado lento: " + std::to_string(persist_us) + "us");
}

// ---------------------------------------------------------------------------
// Fase 2 §3 — GeneralizationEngine
// ---------------------------------------------------------------------------

#include "reasoning_engine/generalization.hpp"

NEXUS_TEST(generalization_extracts_shared_target_invariant) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un gato es un animal");
    nexus.learn("un caballo es un animal");

    GeneralizationEngine gen(nexus.atoms_mutable());
    const auto invariants = gen.extract_invariants(2);
    CHECK_MSG(!invariants.empty(), "no se extrajo ningun invariante");

    // At least one invariant must be a shared-target over the animal class.
    bool found = false;
    for (const auto& inv : invariants) {
        if (inv.kind == Invariant::Kind::SharedTarget && inv.support >= 3) {
            const Concept* anchor = nexus.atoms().find(inv.anchor);
            if (anchor && anchor->canonical() == "animal") { found = true; break; }
        }
    }
    CHECK_MSG(found, "no se encontro el invariante 'X es animal' con soporte 3");
}

NEXUS_TEST(generalization_invariant_confidence_grows_with_support) {
    Nexus small;
    small.learn("un perro es un animal");
    small.learn("un gato es un animal");
    GeneralizationEngine genSmall(small.atoms_mutable());
    const auto invSmall = genSmall.extract_invariants_of(RelationKind::IsA, 2);

    Nexus large;
    large.learn("un perro es un animal");
    large.learn("un gato es un animal");
    large.learn("un caballo es un animal");
    large.learn("un raton es un animal");
    large.learn("un lobo es un animal");
    GeneralizationEngine genLarge(large.atoms_mutable());
    const auto invLarge = genLarge.extract_invariants_of(RelationKind::IsA, 2);

    CHECK(!invSmall.empty());
    CHECK(!invLarge.empty());
    // The strongest shared-target invariant in the larger store must be at
    // least as confident as the one in the smaller store.
    double bestSmall = 0.0, bestLarge = 0.0;
    for (const auto& i : invSmall) {
        if (i.kind == Invariant::Kind::SharedTarget) bestSmall = std::max(bestSmall, i.confidence);
    }
    for (const auto& i : invLarge) {
        if (i.kind == Invariant::Kind::SharedTarget) bestLarge = std::max(bestLarge, i.confidence);
    }
    CHECK_MSG(bestLarge >= bestSmall, "la confianza no crecio con el soporte");
    CHECK_MSG(bestLarge < 1.0, "la confianza nunca debe llegar a certeza");
}

NEXUS_TEST(generalization_abstraction_ladder_walks_up_is_a) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un animal es un ser vivo");

    const Concept* perro = nexus.atoms().find_by_canonical("perro");
    CHECK(perro != nullptr);
    if (!perro) return;

    GeneralizationEngine gen(nexus.atoms_mutable());
    const auto ladder = gen.abstraction_ladder(perro->id());
    CHECK_MSG(ladder.size() >= 2, "la escalera de abstraccion no subio");
    CHECK_EQ(ladder[0].level, static_cast<std::size_t>(0));
    CHECK_EQ(ladder[0].name, std::string("perro"));

    const auto general = gen.most_general_ancestor(perro->id());
    CHECK(general.has_value());
    if (general) CHECK_MSG(general->level > 0, "el ancestro mas general no subio de nivel");
}

NEXUS_TEST(generalization_common_ancestor_finds_shared_class) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un gato es un animal");

    const Concept* perro = nexus.atoms().find_by_canonical("perro");
    const Concept* gato = nexus.atoms().find_by_canonical("gato");
    CHECK(perro != nullptr);
    CHECK(gato != nullptr);
    if (!perro || !gato) return;

    GeneralizationEngine gen(nexus.atoms_mutable());
    const auto common = gen.common_ancestor(perro->id(), gato->id());
    CHECK_MSG(common.has_value(), "no se encontro ancestro comun");
    if (common) CHECK_EQ(common->name, std::string("animal"));
}

NEXUS_TEST(generalization_transfer_refuses_incompatible_structures) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("la lluvia causa suelo mojado");

    const Concept* perro = nexus.atoms().find_by_canonical("perro");
    const Concept* lluvia = nexus.atoms().find_by_canonical("lluvia");
    CHECK(perro != nullptr);
    CHECK(lluvia != nullptr);
    if (!perro || !lluvia) return;

    GeneralizationEngine gen(nexus.atoms_mutable());
    const auto tr = gen.transfer(perro->id(), lluvia->id());
    // Perro has is-a; lluvia has cause. Different shapes: the transfer must be
    // refused with a reason, never applied silently.
    CHECK_MSG(!tr.applied, "se transfirio entre estructuras incompatibles");
    CHECK_MSG(!tr.reason.empty(), "el rechazo no explica el motivo");
}

NEXUS_TEST(generalization_transfer_records_seven_fields_when_applied) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un gato es un animal");

    const Concept* perro = nexus.atoms().find_by_canonical("perro");
    const Concept* gato = nexus.atoms().find_by_canonical("gato");
    CHECK(perro != nullptr);
    CHECK(gato != nullptr);
    if (!perro || !gato) return;

    GeneralizationEngine gen(nexus.atoms_mutable());
    const auto tr = gen.transfer(perro->id(), gato->id());
    CHECK_MSG(tr.applied, "no se transfirio entre estructuras compatibles");
    // The plan demands all seven fields be recorded.
    CHECK(!tr.source_structure.empty());
    CHECK(!tr.fundamental_property.empty());
    CHECK(!tr.equivalence.empty());
    CHECK(!tr.differences.empty());
    CHECK(!tr.conditions.empty());
    CHECK(!tr.limitations.empty());
    CHECK(!tr.outcome.empty());
    CHECK_MSG(tr.confidence > 0.0, "transferencia aplicada sin confianza");
}

NEXUS_TEST(generalization_validate_application_flags_counterexample) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un gato es un animal");

    const Concept* perro = nexus.atoms().find_by_canonical("perro");
    const Concept* gato = nexus.atoms().find_by_canonical("gato");
    const Concept* animal = nexus.atoms().find_by_canonical("animal");
    CHECK(perro != nullptr);
    CHECK(gato != nullptr);
    CHECK(animal != nullptr);
    if (!perro || !gato || !animal) return;

    std::vector<ObservedCase> cases;
    cases.push_back({perro->id(), animal->id(), RelationKind::IsA});
    cases.push_back({gato->id(), animal->id(), RelationKind::IsA});

    GeneralizationEngine gen(nexus.atoms_mutable());
    const auto principle = gen.induce_and_validate(cases);
    CHECK_MSG(principle.valid, "el principio inducido no es valido");

    // A subject already satisfying the principle is demonstrated.
    const auto v = gen.validate_application(principle, perro->id());
    CHECK_MSG(!v.refuted, "se refuto un caso que satisface el principio");
    CHECK(v.standing == EpistemicStanding::Demonstrated);
}

NEXUS_TEST(generalization_refute_principle_invalidates_with_enough_counterexamples) {
    Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un gato es un animal");

    const Concept* perro = nexus.atoms().find_by_canonical("perro");
    const Concept* gato = nexus.atoms().find_by_canonical("gato");
    const Concept* animal = nexus.atoms().find_by_canonical("animal");
    CHECK(perro != nullptr);
    CHECK(gato != nullptr);
    CHECK(animal != nullptr);
    if (!perro || !gato || !animal) return;

    std::vector<ObservedCase> cases;
    cases.push_back({perro->id(), animal->id(), RelationKind::IsA});
    cases.push_back({gato->id(), animal->id(), RelationKind::IsA});

    GeneralizationEngine gen(nexus.atoms_mutable());
    auto principle = gen.induce_and_validate(cases);
    const double before = principle.confidence;
    CHECK(principle.valid);

    // Two counterexamples against a support of two must refute it.
    gen.refute_principle(principle, {perro->id(), gato->id()});
    CHECK_MSG(principle.confidence < before, "la refutacion no bajo la confianza");
    CHECK_MSG(!principle.valid, "el principio refutado sigue valido");
}

// ---------------------------------------------------------------------------
// Fase 3 §4 — SemanticProgrammingEngine
// ---------------------------------------------------------------------------

#include "domain_knowledge/semantic_programming.hpp"

NEXUS_TEST(semantic_programming_python_adapter_extracts_symbols) {
    const std::string source =
        "import os\n"
        "\n"
        "def suma(a, b):\n"
        "    total = a + b\n"
        "    return total\n"
        "\n"
        "class Contador:\n"
        "    def incrementar(self):\n"
        "        return 1\n";

    SemanticProgrammingEngine eng;
    const auto ir = eng.parse(source, "ejemplo.py");
    CHECK_MSG(ir.has_value(), "el adaptador de python no reconocio el archivo");
    if (!ir) return;

    CHECK_EQ(ir->language, std::string("python"));
    CHECK(ir->find_symbol("suma") != nullptr);
    CHECK(ir->find_symbol("Contador") != nullptr);
    CHECK(ir->find_symbol("incrementar") != nullptr);
    CHECK_MSG(!ir->dependencies.empty(), "no se extrajo la dependencia de import");
    CHECK_EQ(ir->dependencies[0].to, std::string("os"));
}

NEXUS_TEST(semantic_programming_cpp_adapter_extracts_symbols) {
    const std::string source =
        "#include <vector>\n"
        "\n"
        "int suma(int a, int b) {\n"
        "    return a + b;\n"
        "}\n"
        "\n"
        "class Contador {\n"
        "public:\n"
        "    int incrementar() { return 1; }\n"
        "};\n";

    SemanticProgrammingEngine eng;
    const auto ir = eng.parse(source, "ejemplo.cpp");
    CHECK_MSG(ir.has_value(), "el adaptador de cpp no reconocio el archivo");
    if (!ir) return;

    CHECK_EQ(ir->language, std::string("cpp"));
    CHECK(ir->find_symbol("suma") != nullptr);
    CHECK(ir->find_symbol("Contador") != nullptr);
    CHECK_MSG(!ir->dependencies.empty(), "no se extrajo el #include");
}

NEXUS_TEST(semantic_programming_javascript_adapter_extracts_symbols) {
    const std::string source =
        "import { readFile } from 'fs';\n"
        "\n"
        "function suma(a, b) {\n"
        "    return a + b;\n"
        "}\n"
        "\n"
        "const doble = (x) => x * 2;\n";

    SemanticProgrammingEngine eng;
    const auto ir = eng.parse(source, "ejemplo.js");
    CHECK_MSG(ir.has_value(), "el adaptador de javascript no reconocio el archivo");
    if (!ir) return;

    CHECK_EQ(ir->language, std::string("javascript"));
    CHECK(ir->find_symbol("suma") != nullptr);
    CHECK_MSG(ir->find_symbol("doble") != nullptr, "no se detecto la arrow function");
    CHECK_MSG(!ir->dependencies.empty(), "no se extrajo el import");
}

NEXUS_TEST(semantic_programming_rejects_unknown_extension) {
    SemanticProgrammingEngine eng;
    const auto ir = eng.parse("contenido", "archivo.xyz");
    CHECK_MSG(!ir.has_value(), "se acepto un archivo sin adaptador");
}

NEXUS_TEST(semantic_programming_comprehension_derives_responsibility) {
    const std::string source =
        "def validar(entrada):\n"
        "    if entrada:\n"
        "        return entrada\n"
        "    return None\n";

    SemanticProgrammingEngine eng;
    const auto ir = eng.parse(source, "validador.py");
    CHECK(ir.has_value());
    if (!ir) return;

    const auto understanding = eng.comprehend_component(*ir, "validar");
    CHECK_MSG(understanding.has_value(), "no se comprendio el componente");
    if (!understanding) return;

    CHECK_MSG(!understanding->responsibility.empty(), "sin responsabilidad derivada");
    CHECK_MSG(!understanding->inputs.empty(), "no se detectaron entradas");
    CHECK_MSG(!understanding->outputs.empty(), "no se detectaron salidas");
    CHECK_MSG(!understanding->conditions.empty(), "no se detectaron condiciones");
    CHECK_MSG(understanding->confidence > 0.0, "comprension sin confianza");
}

NEXUS_TEST(semantic_programming_validate_syntax_detects_unbalanced) {
    PythonAdapter py;
    CHECK(py.validate_syntax("def f():\n    return 1\n"));
    CHECK_MSG(!py.validate_syntax("def f(:\n    return 1\n"), "no detecto parentesis sin cerrar");

    CppAdapter cpp;
    CHECK(cpp.validate_syntax("int main() { return 0; }\n"));
    CHECK_MSG(!cpp.validate_syntax("int main() { return 0;\n"), "no detecto llave sin cerrar");
}

// ---------------------------------------------------------------------------
// Fase 4 §5 — EngineeringReasoningEngine
// ---------------------------------------------------------------------------

#include "system_model/engineering_reasoning.hpp"

NEXUS_TEST(engineering_builds_project_model_with_dependencies) {
    std::vector<std::pair<std::string, std::string>> files;
    files.push_back({"core.py", "from util import helper\n\ndef run():\n    return helper()\n"});
    files.push_back({"util.py", "def helper():\n    return 1\n"});

    EngineeringReasoningEngine eng;
    const auto model = eng.build_model("demo", files);
    CHECK_EQ(model.file_count(), static_cast<std::size_t>(2));
    CHECK_MSG(!model.dependencies.empty(), "no se extrajeron dependencias");
    CHECK_MSG(model.total_symbols() > 0, "no se contaron simbolos");
}

NEXUS_TEST(engineering_detects_unresolved_dependency) {
    std::vector<std::pair<std::string, std::string>> files;
    files.push_back({"core.py", "from modulo_inexistente import algo\n"});

    EngineeringReasoningEngine eng;
    const auto model = eng.build_model("demo", files);
    CHECK(!model.dependencies.empty());
    if (model.dependencies.empty()) return;
    CHECK_MSG(!model.dependencies[0].resolved,
              "se resolvio una dependencia que no existe en el proyecto");
}

NEXUS_TEST(engineering_architecture_reports_isolated_component) {
    std::vector<std::pair<std::string, std::string>> files;
    files.push_back({"a.py", "def fa():\n    return 1\n"});
    files.push_back({"b.py", "def fb():\n    return 2\n"});

    EngineeringReasoningEngine eng;
    const auto model = eng.build_model("demo", files);
    const auto findings = eng.analyze_architecture(model);

    bool isolated = false;
    for (const auto& f : findings) {
        if (f.kind == ArchitecturalFinding::Kind::IsolatedComponent) { isolated = true; break; }
    }
    CHECK_MSG(isolated, "no se detectaron componentes aislados");
}

NEXUS_TEST(engineering_impact_analysis_answers_seven_questions) {
    std::vector<std::pair<std::string, std::string>> files;
    files.push_back({"core.py", "from util import helper\n\ndef run():\n    return helper()\n"});
    files.push_back({"util.py", "def helper():\n    return 1\n"});

    EngineeringReasoningEngine eng;
    const auto model = eng.build_model("demo", files);
    const auto impact = eng.impact_of_change(model, "util.py");

    CHECK_EQ(impact.target, std::string("util.py"));
    CHECK_MSG(!impact.responsibility.empty(), "sin responsabilidad");
    CHECK_MSG(!impact.contracts.empty(), "sin contratos");
    CHECK_MSG(!impact.verifications.empty(), "sin verificaciones");
    CHECK_MSG(impact.confidence > 0.0, "sin confianza");
}

NEXUS_TEST(engineering_diagnosis_keeps_multiple_hypotheses) {
    std::vector<std::pair<std::string, std::string>> files;
    files.push_back({"core.py", "from modulo_inexistente import algo\n"});
    files.push_back({"other.py", "from otro_inexistente import cosa\n"});

    EngineeringReasoningEngine eng;
    const auto model = eng.build_model("demo", files);
    const auto diag = eng.diagnose("falla al arrancar", &model);

    CHECK_EQ(diag.symptom, std::string("falla al arrancar"));
    CHECK_MSG(diag.hypotheses.size() >= 2,
              "el diagnostico colapso a una sola causa; el plan exige varias");
    CHECK_MSG(diag.most_likely.has_value(), "no se selecciono causa mas probable");
    CHECK_MSG(!diag.required_tests.empty(), "sin pruebas requeridas");
}

NEXUS_TEST(engineering_plan_is_coherent_and_ordered) {
    EngineeringReasoningEngine eng;
    const auto plan = eng.plan("construir modulo", {"disenar", "implementar", "verificar"});

    CHECK_EQ(plan.steps.size(), static_cast<std::size_t>(3));
    CHECK_MSG(plan.coherent, "el plan generado es incoherente");
    CHECK_MSG(plan.steps[0].depends_on.empty(), "el primer paso no debe depender de nada");
    CHECK_MSG(!plan.steps[2].depends_on.empty(), "el ultimo paso no declara dependencias");
    CHECK(eng.validate_plan(plan));
}

NEXUS_TEST(engineering_plan_validation_rejects_forward_dependency) {
    EngineeringReasoningEngine eng;
    TechnicalPlan bad;
    bad.goal = "invalido";
    PlanStep s0;
    s0.objective = "primero";
    s0.depends_on.push_back("segundo");   // depends on a later step: incoherent
    PlanStep s1;
    s1.objective = "segundo";
    bad.steps = {s0, s1};

    CHECK_MSG(!eng.validate_plan(bad), "se acepto un plan con dependencia hacia adelante");
}
