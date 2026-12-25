#include "evaluation/aetherlang.hpp"
#include "evaluation/benchmark.hpp"
#include "evaluation/verifier.hpp"
#include "tests/test_harness.hpp"

namespace {

using namespace nexus::evaluation;

NEXUS_TEST(eval_syntax_accepts_balanced_code) {
    SyntaxVerifier v;
    const auto r = v.verify("int main() { int x = (1 + 2) * 3; return x; }", "");
    CHECK(r.valid);
}

NEXUS_TEST(eval_syntax_rejects_unbalanced_paren) {
    SyntaxVerifier v;
    const auto r = v.verify("int main() { int x = (1 + 2; }", "");
    CHECK(!r.valid);
    CHECK(!r.violations.empty());
}

NEXUS_TEST(eval_syntax_ignores_delimiters_in_strings_and_comments) {
    SyntaxVerifier v;
    const auto r = v.verify("// ( unbalanced in comment\n"
                            "const char* s = \"( [ {\";\n"
                            "/* also ( here */\n"
                            "int x = 1;",
                            "");
    CHECK(r.valid);
}

NEXUS_TEST(eval_syntax_rejects_unterminated_string) {
    SyntaxVerifier v;
    const auto r = v.verify("const char* s = \"abc;", "");
    CHECK(!r.valid);
}

NEXUS_TEST(eval_rule_accepts_modus_ponens) {
    RuleVerifier v;
    const auto r = v.verify("mojado", "lluvia\nlluvia=>mojado");
    CHECK(r.valid);
}

NEXUS_TEST(eval_rule_rejects_missing_antecedent) {
    RuleVerifier v;
    const auto r = v.verify("mojado", "frio\nlluvia=>mojado");
    CHECK(!r.valid);
    CHECK(!r.violations.empty());
}

NEXUS_TEST(eval_rule_accepts_stated_fact) {
    RuleVerifier v;
    const auto r = v.verify("lluvia", "lluvia\nlluvia=>mojado");
    CHECK(r.valid);
}

NEXUS_TEST(eval_rule_rejects_underivable_conclusion) {
    RuleVerifier v;
    const auto r = v.verify("nieve", "lluvia\nlluvia=>mojado");
    CHECK(!r.valid);
}

NEXUS_TEST(eval_schema_accepts_complete) {
    SchemaVerifier v;
    const auto r = v.verify("es_un=lenguaje\nuso_correcto=legible\ncriterio=claridad",
                            "es_un,uso_correcto,criterio");
    CHECK(r.valid);
}

NEXUS_TEST(eval_schema_rejects_missing_slot) {
    SchemaVerifier v;
    const auto r = v.verify("es_un=lenguaje\nuso_correcto=", "es_un,uso_correcto");
    CHECK(!r.valid);
    CHECK(!r.violations.empty());
}

NEXUS_TEST(eval_projection_rejects_confidence_not_below_source) {
    ProjectionVerifier v;
    const auto r = v.verify("proyeccion",
                            "source_confidence=0.8;projection_confidence=0.8;differences=2");
    CHECK(!r.valid);
}

NEXUS_TEST(eval_projection_rejects_high_confidence_without_differences) {
    ProjectionVerifier v;
    const auto r = v.verify("proyeccion",
                            "source_confidence=1.0;projection_confidence=0.9;differences=0");
    CHECK(!r.valid);
}

NEXUS_TEST(eval_projection_accepts_hedged) {
    ProjectionVerifier v;
    const auto r = v.verify("proyeccion",
                            "source_confidence=0.9;projection_confidence=0.6;differences=2");
    CHECK(r.valid);
}

NEXUS_TEST(eval_aetherlang_runs_arithmetic) {
    AetherLangInterpreter interp;
    const auto r = interp.run("let x = 2 + 3 * 4\nprint x");
    CHECK(r.ok);
    CHECK_EQ(r.output.size(), 1u);
    CHECK_EQ(r.output[0], std::string("14"));
}

NEXUS_TEST(eval_aetherlang_runs_condition) {
    AetherLangInterpreter interp;
    const auto r = interp.run("let x = 5\nif x > 3 { print 1 } else { print 0 }");
    CHECK_MSG(r.ok, r.error);
    CHECK_EQ(r.output.size(), 1u);
    CHECK_EQ(r.output[0], std::string("1"));
}

NEXUS_TEST(eval_aetherlang_runs_repeat) {
    AetherLangInterpreter interp;
    const auto r = interp.run("let n = 0\nrepeat 3 { let n = n + 1 }\nprint n");
    CHECK_MSG(r.ok, r.error);
    CHECK_EQ(r.output.size(), 1u);
    CHECK_EQ(r.output[0], std::string("3"));
}

NEXUS_TEST(eval_aetherlang_rejects_undefined_variable) {
    AetherLangInterpreter interp;
    const auto r = interp.run("print z");
    CHECK(!r.ok);
    CHECK(!r.error.empty());
}

NEXUS_TEST(eval_aetherlang_rejects_division_by_zero) {
    AetherLangInterpreter interp;
    const auto r = interp.run("let x = 1 / 0");
    CHECK(!r.ok);
}

NEXUS_TEST(eval_benchmark_runs_baseline_battery) {
    BenchmarkRunner runner;
    const auto report = runner.run(baseline_battery(), "test");
    CHECK_EQ(report.total(), 20u);
    CHECK_EQ(report.results.size(), 20u);
    // Every task must produce a verdict, pass or fail. The harness must not
    // swallow exceptions silently.
    for (const auto& r : report.results) {
        CHECK(!r.id.empty());
        CHECK(!r.dimension.empty());
    }
    CHECK(!report.to_json().empty());
}

NEXUS_TEST(eval_benchmark_contains_verifier_is_case_insensitive) {
    // The verifier itself must be case insensitive. This tests the verifier
    // directly: run_one() feeds Nexus' own answer to it, which is the wrong
    // artifact for checking the verifier's normalisation.
    ContainsVerifier v;
    const auto r = v.verify("perro", "PERRO");
    CHECK_MSG(r.valid, r.reason);
}

}  // namespace
