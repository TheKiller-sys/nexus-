#include "test_harness.hpp"
#include "domain_knowledge/code_decomposer.hpp"

#include <iostream>

using namespace nexus::domain;

// Test de diagnóstico: imprime lo que el descomponedor extrae realmente.
NEXUS_TEST(diag_dump_units) {
    const std::string src =
        "void f(int x) {\n"
        "  if (x < 0) { return; }\n"
        "}\n";
    CodeDecomposer dec;
    auto file = dec.decompose("cpp", src, "g.cpp");
    std::cout << "\n[DIAG] line_count=" << file.line_count
              << " verified=" << file.reconstruction_verified
              << " units=" << file.units.size() << "\n";
    for (const auto& u : file.units) {
        std::cout << "[DIAG]  [" << u.line_start << "-" << u.line_end << "] kind="
                  << code_unit_kind_name(u.kind) << " construct=" << u.construct
                  << " nested=" << u.nested << " text=<" << u.source_text << ">\n";
    }
    std::cout.flush();
    CHECK(true);
}
