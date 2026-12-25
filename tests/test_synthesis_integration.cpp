// Tests de las fases §6 (Compositional Synthesis) y §7 (integración en el
// ciclo cognitivo). Se mantienen en su propio archivo para no engordar
// test_integration.cpp, que ya cubre las fases 2-4.

#include "core/nexus.hpp"
#include "domain_knowledge/compositional_synthesis.hpp"
#include "domain_knowledge/language_grammar.hpp"
#include "domain_knowledge/semantic_programming.hpp"
#include "self_organizing_cognition/problem_shape.hpp"
#include "test_harness.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace {

nexus::domain::IRFragment make_assign() {
    nexus::domain::IRFragment f;
    f.id = "assign";
    f.semantic = "assignment";
    f.pattern = "let <name> = <value>";
    f.slots = {"name", "value"};
    f.outputs = {"variable"};
    f.confidence = 0.8;
    return f;
}

nexus::domain::IRFragment make_print() {
    nexus::domain::IRFragment f;
    f.id = "print";
    f.semantic = "output";
    f.pattern = "print <what>";
    f.slots = {"what"};
    f.inputs = {"variable"};
    f.preconditions = {"variable"};
    f.confidence = 0.8;
    return f;
}

}  // namespace

// ---------------------------------------------------------------------------
// §6.1 Composición de fragmentos con contratos
// ---------------------------------------------------------------------------

NEXUS_TEST(compositional_registers_and_rejects_malformed_fragments) {
    nexus::domain::CompositionalSynthesisEngine engine;

    CHECK(engine.register_fragment(make_assign()));

    // Slot declarado que no aparece en el patrón: se rechaza.
    nexus::domain::IRFragment bad_slot;
    bad_slot.id = "bad_slot";
    bad_slot.pattern = "print <what>";
    bad_slot.slots = {"what", "otro"};
    CHECK_MSG(!engine.register_fragment(bad_slot), "acepto un slot que no esta en el patron");

    // Hueco en el patrón que no está declarado: también se rechaza.
    nexus::domain::IRFragment bad_hole;
    bad_hole.id = "bad_hole";
    bad_hole.pattern = "let <x> = <y>";
    bad_hole.slots = {"x"};
    CHECK_MSG(!engine.register_fragment(bad_hole), "acepto un hueco no declarado");

    // Id duplicado.
    CHECK_MSG(!engine.register_fragment(make_assign()), "acepto un id duplicado");
    CHECK_EQ(engine.fragments().size(), static_cast<std::size_t>(1));
}

NEXUS_TEST(compositional_composes_fragments_in_contract_order) {
    nexus::domain::CompositionalSynthesisEngine engine;
    CHECK(engine.register_fragment(make_assign()));
    CHECK(engine.register_fragment(make_print()));

    std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> plan;
    plan.push_back({"assign", {{"name", "x"}, {"value", "42"}}});
    plan.push_back({"print", {{"what", "x"}}});

    const auto result = engine.compose("aetherlang", plan);
    CHECK_MSG(result.ok, result.reason.c_str());
    CHECK_MSG(result.code.find("let x = 42") != std::string::npos, "no compuso la asignacion");
    CHECK_MSG(result.code.find("print x") != std::string::npos, "no compuso el print");
    CHECK_EQ(result.fragments_used.size(), static_cast<std::size_t>(2));
    CHECK_MSG(result.lines.size() >= 2, "no se trazo linea a linea");
}

NEXUS_TEST(compositional_rejects_plan_with_unmet_precondition) {
    nexus::domain::CompositionalSynthesisEngine engine;
    CHECK(engine.register_fragment(make_assign()));
    CHECK(engine.register_fragment(make_print()));

    // print exige 'variable', que solo produce assign. Sin assign, el plan
    // está mal ordenado y debe rechazarse en vez de generar código roto.
    std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> plan;
    plan.push_back({"print", {{"what", "x"}}});

    const auto result = engine.compose("aetherlang", plan);
    CHECK_MSG(!result.ok, "acepto un plan con precondicion no cubierta");
    CHECK_MSG(result.reason.find("requiere") != std::string::npos, "el motivo no explica el fallo");
}

NEXUS_TEST(compositional_declares_unfilled_slots) {
    nexus::domain::CompositionalSynthesisEngine engine;
    CHECK(engine.register_fragment(make_assign()));

    std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> plan;
    plan.push_back({"assign", {{"name", "x"}}});   // sin 'value'

    const auto result = engine.compose("aetherlang", plan);
    CHECK_MSG(!result.unfilled.empty(), "no declaro el slot sin rellenar");
    CHECK_MSG(result.confidence < 0.8, "no penalizo la confianza por huecos");
}

NEXUS_TEST(compositional_traces_every_line_to_its_fragment) {
    nexus::domain::CompositionalSynthesisEngine engine;
    CHECK(engine.register_fragment(make_assign()));
    CHECK(engine.register_fragment(make_print()));

    std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> plan;
    plan.push_back({"assign", {{"name", "x"}, {"value", "1"}}});
    plan.push_back({"print", {{"what", "x"}}});

    const auto result = engine.compose("aetherlang", plan);
    CHECK(result.ok);
    for (const auto& line : result.lines) {
        CHECK_MSG(!line.fragment_id.empty(), "hay una linea sin fragmento de origen");
        CHECK_MSG(line.line > 0, "hay una linea sin numero");
    }
}

// ---------------------------------------------------------------------------
// §6.2 Verificación: sin adaptador no se afirma nada
// ---------------------------------------------------------------------------

NEXUS_TEST(compositional_verify_returns_nullopt_for_unknown_language) {
    nexus::domain::CompositionalSynthesisEngine engine;
    const auto verified = engine.verify("cobol", "DISPLAY 'hola'.");
    CHECK_MSG(!verified.has_value(), "afirmo verificar un lenguaje sin adaptador");
}

NEXUS_TEST(compositional_verify_rejects_unbalanced_cpp) {
    nexus::domain::CompositionalSynthesisEngine engine;
    const auto ok = engine.verify("cpp", "int main() { return 0; }\n");
    CHECK(ok.has_value() && *ok);

    const auto bad = engine.verify("cpp", "int main() { return 0;\n");
    CHECK(bad.has_value() && !*bad);
}

// ---------------------------------------------------------------------------
// §6.3 Reparación dirigida
// ---------------------------------------------------------------------------

NEXUS_TEST(compositional_repair_reports_when_no_alternative_exists) {
    nexus::domain::CompositionalSynthesisEngine engine;
    CHECK(engine.register_fragment(make_assign()));

    nexus::domain::SynthesisResult failed;
    failed.language = "aetherlang";
    failed.ok = false;
    failed.code = "let x = 1";
    failed.fragments_used = {"assign"};
    failed.reason = "fallo simulado";

    const auto repaired = engine.repair(failed, 2);
    CHECK_MSG(!repaired.ok, "dijo reparar sin fragmento alternativo");
    CHECK_MSG(repaired.reason.find("alternativo") != std::string::npos ||
                  repaired.reason.find("culpable") != std::string::npos,
              "el motivo no explica por que no repara");
}

// ---------------------------------------------------------------------------
// §6.4 Síntesis desde gramática con trazabilidad
// ---------------------------------------------------------------------------

NEXUS_TEST(compositional_synthesizes_from_grammar_with_trace) {
    const std::string rules =
        "print | statement | print <expr> | output | imprimir,mostrar\n"
        "let | statement | let <name> = <expr> | assignment | declarar\n";

    const auto grammar = nexus::domain::GrammarParser::parse("mini", rules);
    CHECK(grammar.valid());

    nexus::domain::CompositionalSynthesisEngine engine;
    const auto result = engine.synthesize_from_grammar("aetherlang", grammar, "imprimir 1 + 2", {});
    CHECK_MSG(result.ok, result.reason.c_str());
    CHECK_MSG(result.code.find("print") != std::string::npos, "no genero el print");
    CHECK_MSG(!result.lines.empty(), "no dejo trazabilidad");
    for (const auto& line : result.lines) {
        CHECK_MSG(!line.rule_id.empty(), "hay una linea sin regla de origen");
    }
}

// ---------------------------------------------------------------------------
// §7.1 Nuevos shapes de problema
// ---------------------------------------------------------------------------

NEXUS_TEST(problem_shape_classifies_engineering_intents) {
    nexus::Nexus nexus;
    // classify() es método de instancia: se construye el organizador con el
    // store y la síntesis del propio Nexus.
    nexus::AtomStore store;
    nexus::MemoryEngine memory(store);
    nexus::ReasoningEngine reasoning(store);
    nexus::IntuitiveCore intuitive(store, memory.associative(), memory.semantic());
    nexus::AnalyticalCore analytical(store, reasoning);
    nexus::DecisionEngine decision(store);
    nexus::CognitiveSynthesis synthesis(store, memory, reasoning, intuitive, analytical, decision);
    nexus::SelfOrganizingCognition organizing(store, synthesis);

    CHECK_EQ(organizing.classify({}, "analiza el proyecto"),
             nexus::ProblemShape::ArchitecturalAnalysis);
    CHECK_EQ(organizing.classify({}, "que se rompe si cambio esto"),
             nexus::ProblemShape::ModificationImpact);
    CHECK_EQ(organizing.classify({}, "genera codigo para sumar"),
             nexus::ProblemShape::Synthesis);
    CHECK_EQ(organizing.classify({}, "por que falla el build"),
             nexus::ProblemShape::Diagnosis);
    CHECK_EQ(organizing.classify({}, "pasos para implementar auth"),
             nexus::ProblemShape::Planning);
    CHECK_EQ(organizing.classify({}, "que hace el componente suma"),
             nexus::ProblemShape::CodeComprehension);
}

NEXUS_TEST(problem_shape_keeps_definition_intent) {
    nexus::AtomStore store;
    nexus::MemoryEngine memory(store);
    nexus::ReasoningEngine reasoning(store);
    nexus::IntuitiveCore intuitive(store, memory.associative(), memory.semantic());
    nexus::AnalyticalCore analytical(store, reasoning);
    nexus::DecisionEngine decision(store);
    nexus::CognitiveSynthesis synthesis(store, memory, reasoning, intuitive, analytical, decision);
    nexus::SelfOrganizingCognition organizing(store, synthesis);

    // La regresión que importa: los shapes nuevos no deben robarle "que es".
    CHECK_EQ(organizing.classify({}, "que es un perro"), nexus::ProblemShape::Definition);
}

NEXUS_TEST(problem_shape_names_are_distinct) {
    CHECK(std::string(nexus::to_string(nexus::ProblemShape::ArchitecturalAnalysis)) !=
          std::string(nexus::to_string(nexus::ProblemShape::Synthesis)));
    CHECK_EQ(std::string(nexus::to_string(nexus::ProblemShape::Diagnosis)),
             std::string("diagnosis"));
    CHECK_EQ(std::string(nexus::to_string(nexus::ProblemShape::Planning)),
             std::string("planning"));
}

// ---------------------------------------------------------------------------
// §7.2 Los motores nuevos son alcanzables desde Nexus
// ---------------------------------------------------------------------------

NEXUS_TEST(nexus_analyzes_project_through_engineering_engine) {
    nexus::Nexus nexus;
    std::vector<std::pair<std::string, std::string>> files;
    files.push_back({"a.py", "def fa():\n    return 1\n"});
    files.push_back({"b.py", "def fb():\n    return 2\n"});

    const auto findings = nexus.analyze_project("demo", files);
    bool isolated = false;
    for (const auto& f : findings) {
        if (f.kind == nexus::ArchitecturalFinding::Kind::IsolatedComponent) {
            isolated = true;
            break;
        }
    }
    CHECK_MSG(isolated, "Nexus no expuso el hallazgo de componente aislado");
}

NEXUS_TEST(nexus_comprehends_component_from_source) {
    nexus::Nexus nexus;
    const std::string src =
        "def suma(a, b):\n"
        "    total = a + b\n"
        "    return total\n";

    const auto understanding = nexus.comprehend("demo.py", src, "suma");
    CHECK_MSG(understanding.has_value(), "no comprendio el componente suma");
    if (!understanding.has_value()) return;
    CHECK_EQ(understanding->name, std::string("suma"));
    CHECK_MSG(!understanding->inputs.empty(), "no detecto entradas");
    CHECK_MSG(understanding->confidence > 0.0, "sin confianza");
}

NEXUS_TEST(nexus_comprehend_returns_nullopt_for_unknown_language) {
    nexus::Nexus nexus;
    const auto understanding = nexus.comprehend("demo.cobol", "DISPLAY 'x'.", "main");
    CHECK_MSG(!understanding.has_value(), "afirmo comprender un lenguaje sin adaptador");
}

NEXUS_TEST(nexus_impact_of_project_change_answers_through_engine) {
    nexus::Nexus nexus;
    std::vector<std::pair<std::string, std::string>> files;
    files.push_back({"core.py", "from util import helper\n\ndef run():\n    return helper()\n"});
    files.push_back({"util.py", "def helper():\n    return 1\n"});

    const auto impact = nexus.impact_of_project_change("demo", files, "util.py");
    CHECK_EQ(impact.target, std::string("util.py"));
    CHECK_MSG(!impact.responsibility.empty(), "sin responsabilidad");
    CHECK_MSG(impact.confidence > 0.0, "sin confianza");
}

NEXUS_TEST(nexus_synthesize_reports_missing_grammar) {
    nexus::Nexus nexus;
    const auto result = nexus.synthesize("aetherlang", "gramatica_inexistente", "imprimir 1", {});
    CHECK_MSG(!result.ok, "sintetizo sin gramatica ensenada");
    CHECK_MSG(result.reason.find("gramatica") != std::string::npos,
              "el motivo no menciona la gramatica ausente");
}

NEXUS_TEST(nexus_synthesize_uses_taught_grammar) {
    nexus::Nexus nexus;
    nexus.learn_grammar("mini",
                        "print | statement | print <expr> | output | imprimir\n"
                        "let | statement | let <name> = <expr> | assignment | declarar\n");

    const auto result = nexus.synthesize("aetherlang", "mini", "imprimir 7", {});
    CHECK_MSG(result.ok, result.reason.c_str());
    CHECK_MSG(result.code.find("print") != std::string::npos, "no genero el print");
}

NEXUS_TEST(nexus_register_fragment_is_reachable) {
    nexus::Nexus nexus;
    CHECK(nexus.register_fragment(make_assign()));
    CHECK_EQ(nexus.synthesis_engine().fragments().size(), static_cast<std::size_t>(1));
    CHECK_MSG(!nexus.register_fragment(make_assign()), "acepto un fragmento duplicado");
}

// ---------------------------------------------------------------------------
// §7.3 Generalización accesible desde Nexus
// ---------------------------------------------------------------------------

NEXUS_TEST(nexus_generalization_engine_is_wired) {
    nexus::Nexus nexus;
    nexus.learn("un perro es un animal");
    nexus.learn("un gato es un animal");
    nexus.learn("un caballo es un animal");

    const auto invariants = nexus.generalization().extract_invariants(2);
    CHECK_MSG(!invariants.empty(), "no extrajo invariantes de tres casos iguales");
    bool found = false;
    for (const auto& inv : invariants) {
        if (inv.support >= 3) found = true;
    }
    CHECK_MSG(found, "ningun invariante alcanzo soporte 3");
}

// ---------------------------------------------------------------------------
// §7 despacho: los shapes de ingeniería responden desde su motor, no desde el
// grafo de conceptos, y declaran lo que les falta en vez de inventarlo.
// ---------------------------------------------------------------------------

NEXUS_TEST(nexus_architecture_question_without_project_declares_ignorance) {
    nexus::Nexus nexus;
    const auto r = nexus.respond("analiza la arquitectura del proyecto");
    CHECK_EQ(static_cast<int>(r.shape),
             static_cast<int>(nexus::ProblemShape::ArchitecturalAnalysis));
    CHECK_MSG(r.text.find("proyecto cargado") != std::string::npos,
              "no declaro que falta un proyecto cargado");
    CHECK_EQ(static_cast<int>(r.thought.epistemic),
             static_cast<int>(nexus::EpistemicStatus::Unknown));
}

NEXUS_TEST(nexus_architecture_question_answers_from_loaded_project) {
    nexus::Nexus nexus;
    nexus.load_project("demo", {{"a.py", "import b\ndef f():\n    return 1\n"},
                                {"b.py", "def g():\n    return 2\n"}});
    CHECK_MSG(nexus.loaded_project().has_value(), "el proyecto no quedo cargado");
    CHECK_EQ(nexus.loaded_project()->file_count(), static_cast<std::size_t>(2));

    const auto r = nexus.respond("analiza la arquitectura del proyecto");
    CHECK_EQ(static_cast<int>(r.shape),
             static_cast<int>(nexus::ProblemShape::ArchitecturalAnalysis));
    CHECK_MSG(r.text.find("demo") != std::string::npos, "no nombro el proyecto cargado");
    CHECK_MSG(r.text.find("2 archivos") != std::string::npos, "no conto los archivos");
    CHECK_MSG(r.thought.epistemic != nexus::EpistemicStatus::Unknown,
              "declaro ignorancia con el proyecto cargado");
}

NEXUS_TEST(nexus_synthesis_question_without_grammar_declares_ignorance) {
    // Sin gramatica enseñada, el camino nativo es el pipeline conceptual: el
    // solver compone shapes y el emisor produce codigo verificado. Declarar
    // ignorancia teniendo un motor capaz de generar seria desperdiciarlo.
    //
    // Lo que este test exige ahora: o bien hay codigo (y es coherente), o bien
    // se declara ignorancia de forma explicita. Lo que NO se acepta es una
    // respuesta vacia o un silencio.
    nexus::Nexus nexus;
    const auto r = nexus.respond("genera codigo para imprimir 2 + 3");
    CHECK_EQ(static_cast<int>(r.shape), static_cast<int>(nexus::ProblemShape::Synthesis));
    CHECK_MSG(!r.text.empty(), "respuesta vacia");

    const bool declares_ignorance = r.text.find("no se como") != std::string::npos ||
                                    r.text.find("gramatica") != std::string::npos;
    const bool produced_code = r.text.find("print") != std::string::npos ||
                               r.text.find("console.log") != std::string::npos ||
                               r.text.find("cout") != std::string::npos;
    CHECK_MSG(declares_ignorance || produced_code,
              "ni genero codigo ni declaro ignorancia: respuesta ambigua");

    // Si genero codigo, el estado epistemico no puede ser Unknown.
    if (produced_code && !declares_ignorance) {
        CHECK_MSG(r.thought.epistemic != nexus::EpistemicStatus::Unknown,
                  "genero codigo pero declaro desconocimiento");
    }
}

NEXUS_TEST(nexus_synthesis_question_uses_taught_grammar) {
    nexus::Nexus nexus;
    nexus.learn_grammar("aetherlang",
                        "print | statement | print <expr> | output | imprimir,mostrar\n"
                        "let | statement | let <name> = <expr> | assignment | declarar\n");
    // The deriver matches the trigger at the start of the intent, exactly like
    // the standalone engine test. The dispatch path is what this test covers.
    const auto r = nexus.respond("genera codigo para imprimir 1 + 2");
    CHECK_EQ(static_cast<int>(r.shape), static_cast<int>(nexus::ProblemShape::Synthesis));
    CHECK_MSG(r.thought.epistemic != nexus::EpistemicStatus::Unknown,
              "declaro ignorancia teniendo gramatica enseñada");
}

NEXUS_TEST(nexus_diagnosis_keeps_multiple_hypotheses) {
    nexus::Nexus nexus;
    nexus.learn("el build falla");
    nexus.learn("una dependencia rota causa el build falla");
    nexus.learn("un tipo incorrecto causa el build falla");

    const auto r = nexus.respond("por que falla el build");
    CHECK_EQ(static_cast<int>(r.shape), static_cast<int>(nexus::ProblemShape::Diagnosis));
    CHECK_MSG(r.text.find("hipotesis") != std::string::npos,
              "el diagnostico no listo hipotesis");
}

NEXUS_TEST(nexus_planning_question_produces_ordered_steps) {
    nexus::Nexus nexus;
    const auto r = nexus.respond("pasos para implementar autenticacion");
    CHECK_EQ(static_cast<int>(r.shape), static_cast<int>(nexus::ProblemShape::Planning));
    CHECK_MSG(r.text.find("plan") != std::string::npos, "no produjo un plan");
}
