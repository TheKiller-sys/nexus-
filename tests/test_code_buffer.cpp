// §7 — CodeComprehension over a pasted buffer.
//
// These tests pin the contract the benchmark measures: a turn that is source
// code is buffered, and the next turn can ask about a component of it without
// any project loaded on disk.

#include "test_harness.hpp"

#include "core/nexus.hpp"
#include "domain_knowledge/semantic_programming.hpp"

using namespace nexus;

namespace {

std::string symbol_dump(const ProgramIR& ir) {
    std::string out;
    for (const auto& s : ir.symbols) {
        out += s.name + "(" + to_string(s.kind) + ") ";
    }
    return out;
}

}  // namespace

NEXUS_TEST(code_buffer_acknowledges_pasted_python) {
    Nexus n;
    const auto r = n.respond("def suma(a, b):\n    return a + b");
    CHECK(r.text.find("codigo recibido") != std::string::npos);
}

NEXUS_TEST(code_buffer_python_adapter_sees_the_function) {
    // The buffer path depends on the adapter producing the symbol at all.
    SemanticProgrammingEngine eng;
    const auto ir = eng.parse_as("python", "def suma(a, b):\n    return a + b", "buffer");
    CHECK(ir.has_value());
    if (ir) {
        CHECK_MSG(ir->find_symbol("suma") != nullptr, "simbolos: " + symbol_dump(*ir));
    }
}

NEXUS_TEST(code_buffer_answers_question_about_buffered_function) {
    Nexus n;
    const auto first = n.respond("def suma(a, b):\n    return a + b");
    CHECK_MSG(first.text.find("codigo recibido") != std::string::npos,
              "primer turno: " + first.text);
    const std::size_t buffered = n.buffered_code_size();
    CHECK_MSG(buffered > 0, "buffer vacio tras el primer turno");
    const auto r = n.respond("que es suma en el codigo");
    CHECK_MSG(r.text.find("suma") != std::string::npos, "respuesta real: " + r.text);
    CHECK(r.text.find("no tengo ningun proyecto") == std::string::npos);
}

NEXUS_TEST(code_buffer_lists_python_imports) {
    Nexus n;
    (void)n.respond("import os\nprint(os.getcwd())");
    const auto r = n.respond("que importa el codigo");
    CHECK(r.text.find("os") != std::string::npos);
}

NEXUS_TEST(code_buffer_lists_cpp_includes) {
    Nexus n;
    (void)n.respond("#include <iostream>\nint suma(int a, int b) { return a + b; }");
    const auto r = n.respond("que incluye el codigo");
    CHECK(r.text.find("iostream") != std::string::npos);
}

NEXUS_TEST(code_buffer_refuses_without_buffer_or_project) {
    Nexus n;
    const auto r = n.respond("que es suma en el codigo");
    // Without a buffer the turn is a plain definition question over an empty
    // store, so the honest answer is an ignorance declaration. Either wording
    // is acceptable; inventing an answer is not.
    const bool declares_ignorance = r.text.find("no tengo") != std::string::npos ||
                                    r.text.find("no se") != std::string::npos;
    CHECK(declares_ignorance);
}
