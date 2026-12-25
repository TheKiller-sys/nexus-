// §Fase 1-5 — Pipeline de síntesis: AbstractProgram → emisor → verificación.
//
// Estos tests fijan el contrato del desacoplamiento semántica/sintaxis:
//   - El AST valida estructuralmente.
//   - El mismo AST se emite a Python, JavaScript y C++.
//   - Cada emisión pasa el verificador real del lenguaje (si está disponible).
//   - Una intención fuera del catálogo NO inventa estructura.

#include "test_harness.hpp"

#include "domain_knowledge/abstract_program.hpp"
#include "domain_knowledge/emit/emitter.hpp"
#include "domain_knowledge/emit/verifier.hpp"
#include "domain_knowledge/problem_solver.hpp"

using namespace nexus;
using namespace nexus::abstract;
using namespace nexus::domain;

// ---------------------------------------------------------------------------
// Fase 1 — AbstractProgram
// ---------------------------------------------------------------------------

NEXUS_TEST(abstract_program_validates_simple_count_loop) {
    AbstractProgram p;
    auto init = make_let("i", make_int(1), "int");
    auto cond = make_binary(BinaryOp::Le, make_var("i"), make_int(10));
    auto step = make_assign("i", make_binary(BinaryOp::Add, make_var("i"), make_int(1)));
    p.statements.push_back(make_for(init, cond, step, {make_print(make_var("i"))}));

    const auto rep = validate(p);
    CHECK(rep.ok);
    CHECK(rep.issues.empty());
}

NEXUS_TEST(abstract_program_rejects_return_outside_function) {
    AbstractProgram p;
    p.statements.push_back(make_return(make_int(0)));

    const auto rep = validate(p);
    CHECK(!rep.ok);
    CHECK(!rep.issues.empty());
}

NEXUS_TEST(abstract_program_rejects_empty_program) {
    AbstractProgram p;
    const auto rep = validate(p);
    CHECK(!rep.ok);
}

NEXUS_TEST(abstract_program_rejects_if_without_body) {
    AbstractProgram p;
    p.statements.push_back(make_if(make_bool(true), {}));

    const auto rep = validate(p);
    CHECK(!rep.ok);
}

NEXUS_TEST(abstract_program_describes_structure) {
    AbstractProgram p;
    p.statements.push_back(make_print(make_string("hola")));
    const auto text = describe(p);
    CHECK(text.find("PRINT") != std::string::npos);
    CHECK(text.find("hola") != std::string::npos);
}

// ---------------------------------------------------------------------------
// Fase 2 — ProblemSolver
// ---------------------------------------------------------------------------

NEXUS_TEST(problem_solver_classifies_count_range) {
    CHECK(classify_intent("dame un script que cuente del 1 al 10") ==
          ProblemShape::CountRange);
    CHECK(classify_intent("cuenta del 0 al 5 en python") == ProblemShape::CountRange);
}

NEXUS_TEST(problem_solver_classifies_function_def) {
    CHECK(classify_intent("una funcion que sume a y b") == ProblemShape::FunctionDef);
}

NEXUS_TEST(problem_solver_classifies_conditional_output) {
    CHECK(classify_intent("si edad >= 18 imprime adulto") ==
          ProblemShape::ConditionalOutput);
}

NEXUS_TEST(problem_solver_classifies_unknown) {
    CHECK(classify_intent("cual es el sentido de la vida") == ProblemShape::Unknown);
}

NEXUS_TEST(problem_solver_builds_count_range_ast) {
    const auto r = solve("cuenta del 1 al 10");
    CHECK(r.ok);
    CHECK(r.shape == ProblemShape::CountRange);
    CHECK(!r.program.statements.empty());
    const auto rep = validate(r.program);
    CHECK(rep.ok);
}

NEXUS_TEST(problem_solver_builds_function_ast) {
    const auto r = solve("una funcion que sume a y b");
    CHECK(r.ok);
    CHECK(r.shape == ProblemShape::FunctionDef);
    CHECK(!r.program.functions.empty());
    CHECK(r.program.functions.front().params.size() == 2);
    const auto rep = validate(r.program);
    CHECK(rep.ok);
}

NEXUS_TEST(problem_solver_unknown_intent_does_not_invent) {
    const auto r = solve("escribe un servidor http con websockets");
    CHECK(!r.ok);
    CHECK(r.shape == ProblemShape::Unknown);
    CHECK(!r.reason.empty());
}

NEXUS_TEST(problem_solver_count_range_needs_two_numbers) {
    const auto r = solve("cuenta del 1 al final");
    CHECK(!r.ok);
    CHECK(r.reason.find("dos numeros") != std::string::npos);
}

// ---------------------------------------------------------------------------
// Fase 3 — Emisores
// ---------------------------------------------------------------------------

namespace {

AbstractProgram sample_count_program() {
    AbstractProgram p;
    auto init = make_let("i", make_int(1), "int");
    auto cond = make_binary(BinaryOp::Le, make_var("i"), make_int(3));
    auto step = make_assign("i", make_binary(BinaryOp::Add, make_var("i"), make_int(1)));
    p.statements.push_back(make_for(init, cond, step, {make_print(make_var("i"))}));
    return p;
}

}  // namespace

NEXUS_TEST(emitter_python_produces_while_for_c_style_for) {
    auto em = emit::make_python_emitter();
    CHECK(em != nullptr);
    const auto r = em->emit(sample_count_program());
    CHECK(r.ok);
    CHECK(r.code.find("i = 1") != std::string::npos);
    CHECK(r.code.find("while") != std::string::npos);
    CHECK(r.code.find("print(i)") != std::string::npos);
}

NEXUS_TEST(emitter_javascript_produces_c_style_for) {
    auto em = emit::make_javascript_emitter();
    CHECK(em != nullptr);
    const auto r = em->emit(sample_count_program());
    CHECK(r.ok);
    CHECK(r.code.find("for (") != std::string::npos);
    CHECK(r.code.find("console.log") != std::string::npos);
}

NEXUS_TEST(emitter_cpp_produces_main_and_loop) {
    auto em = emit::make_cpp_emitter();
    CHECK(em != nullptr);
    const auto r = em->emit(sample_count_program());
    CHECK(r.ok);
    CHECK(r.code.find("int main()") != std::string::npos);
    CHECK(r.code.find("std::cout") != std::string::npos);
}

NEXUS_TEST(emitter_factory_rejects_unknown_language) {
    auto em = emit::make_emitter("cobol");
    CHECK(em == nullptr);
}

NEXUS_TEST(emitter_factory_accepts_aliases) {
    CHECK(emit::make_emitter("py") != nullptr);
    CHECK(emit::make_emitter("js") != nullptr);
    CHECK(emit::make_emitter("c++") != nullptr);
}

// ---------------------------------------------------------------------------
// Fase 4 — Verificación externa
// ---------------------------------------------------------------------------

NEXUS_TEST(verifier_python_accepts_valid_code) {
    const auto r = emit::verify_python("x = 1\nprint(x)\n");
    if (!r.available) return;  // python no instalado: no se puede verificar
    CHECK(r.ok);
}

NEXUS_TEST(verifier_python_rejects_invalid_code) {
    const auto r = emit::verify_python("def f(:\n  pass\n");
    if (!r.available) return;
    CHECK(!r.ok);
}

// ---------------------------------------------------------------------------
// Fase 5 — Pipeline completo: intención → AST → código verificado
// ---------------------------------------------------------------------------

NEXUS_TEST(pipeline_count_range_emits_valid_python) {
    const auto solved = solve("cuenta del 1 al 10");
    CHECK(solved.ok);
    auto em = emit::make_python_emitter();
    const auto emitted = em->emit(solved.program);
    CHECK(emitted.ok);
    const auto verified = emit::verify_python(emitted.code);
    if (verified.available) {
        CHECK(verified.ok);
    }
}

NEXUS_TEST(pipeline_conditional_output_emits_valid_python) {
    const auto solved = solve("si edad >= 18 imprime adulto");
    CHECK(solved.ok);
    auto em = emit::make_python_emitter();
    const auto emitted = em->emit(solved.program);
    CHECK(emitted.ok);
    const auto verified = emit::verify_python(emitted.code);
    if (verified.available) {
        CHECK(verified.ok);
    }
}

NEXUS_TEST(pipeline_function_def_emits_valid_python) {
    const auto solved = solve("una funcion que sume a y b");
    CHECK(solved.ok);
    auto em = emit::make_python_emitter();
    const auto emitted = em->emit(solved.program);
    CHECK(emitted.ok);
    CHECK(emitted.code.find("def sumar") != std::string::npos);
    const auto verified = emit::verify_python(emitted.code);
    if (verified.available) {
        CHECK(verified.ok);
    }
}

NEXUS_TEST(pipeline_same_ast_emits_to_three_languages) {
    const auto solved = solve("cuenta del 1 al 5");
    CHECK(solved.ok);

    auto py = emit::make_python_emitter();
    auto js = emit::make_javascript_emitter();
    auto cpp = emit::make_cpp_emitter();

    const auto py_r = py->emit(solved.program);
    const auto js_r = js->emit(solved.program);
    const auto cpp_r = cpp->emit(solved.program);

    CHECK(py_r.ok);
    CHECK(js_r.ok);
    CHECK(cpp_r.ok);
    CHECK(py_r.code != js_r.code);
    CHECK(js_r.code != cpp_r.code);
}
