// Tests de las fases 4, 5 y 6 del plan de composición:
//   - IntentDecompositionEngine (Fase 4)
//   - ConceptualCompositionSolver (Fase 5)
//   - Integración con ConceptualRetrievalEngine (Fase 6)

#include "test_harness.hpp"

#include "cognitive_atoms/atom_store.hpp"
#include "domain_knowledge/composable_shape.hpp"
#include "reasoning_engine/composition_solver.hpp"
#include "reasoning_engine/conceptual_retrieval.hpp"
#include "reasoning_engine/generalization.hpp"
#include "reasoning_engine/intent_decomposition.hpp"
#include "semantic_engine/semantic_engine.hpp"

using namespace nexus;
using namespace nexus::reasoning;
using namespace nexus::domain::composable;

// ---------------------------------------------------------------------------
// Fase 4 — IntentDecompositionEngine
// ---------------------------------------------------------------------------

NEXUS_TEST(intent_decomposition_recognizes_accumulate) {
    IntentDecompositionEngine engine;
    const auto d = engine.decompose("suma los numeros del 1 al 100");
    CHECK(d.actionable());
    bool has_accumulate = false;
    for (const auto& op : d.operations) {
        if (op.kind == OperationKind::Accumulate) has_accumulate = true;
    }
    CHECK(has_accumulate);
    CHECK_EQ(d.numbers.size(), std::size_t{2});
    CHECK_EQ(d.numbers[0], 1LL);
    CHECK_EQ(d.numbers[1], 100LL);
}

NEXUS_TEST(intent_decomposition_recognizes_select_even) {
    IntentDecompositionEngine engine;
    const auto d = engine.decompose("filtra los numeros pares");
    CHECK(d.actionable());
    bool has_select = false;
    for (const auto& op : d.operations) {
        if (op.kind == OperationKind::Select) {
            has_select = true;
            CHECK_EQ(op.detail, std::string{"even"});
        }
    }
    CHECK(has_select);
}

NEXUS_TEST(intent_decomposition_recognizes_output) {
    IntentDecompositionEngine engine;
    const auto d = engine.decompose("imprime el resultado");
    CHECK(d.actionable());
    bool has_output = false;
    for (const auto& op : d.operations) {
        if (op.kind == OperationKind::Output) has_output = true;
    }
    CHECK(has_output);
}

NEXUS_TEST(intent_decomposition_unknown_intent_is_not_actionable) {
    IntentDecompositionEngine engine;
    const auto d = engine.decompose("xyzzy plugh");
    CHECK(!d.actionable());
    CHECK(!d.missing.empty());
}

NEXUS_TEST(intent_decomposition_detects_language) {
    IntentDecompositionEngine engine;
    const auto d = engine.decompose("imprime 1 en javascript");
    CHECK_EQ(d.language_hint, std::string{"javascript"});
}

NEXUS_TEST(intent_decomposition_preserves_operation_order) {
    IntentDecompositionEngine engine;
    const auto d = engine.decompose("recibe numeros, filtra los pares y suma el total");
    CHECK(d.operations.size() >= 3);
    CHECK_EQ(std::string{to_string(d.operations[0].kind)}, std::string{"input"});
}

// ---------------------------------------------------------------------------
// Fase 5 — ConceptualCompositionSolver
// ---------------------------------------------------------------------------

namespace {

DecomposedIntent make_intent(std::vector<OperationKind> ops,
                             std::vector<long long> numbers = {}) {
    DecomposedIntent d;
    d.raw = "test";
    for (auto k : ops) {
        DetectedOperation op;
        op.kind = k;
        op.trigger = to_string(k);
        d.operations.push_back(op);
    }
    d.numbers = std::move(numbers);
    d.entities.push_back("numeros");
    return d;
}

}  // namespace

NEXUS_TEST(composition_single_operation_produces_program) {
    ConceptualCompositionSolver solver;
    const auto& catalog = standard_catalog();
    ConceptualContext ctx;
    const auto intent = make_intent({OperationKind::Repeat}, {1, 10});
    const auto r = solver.solve(intent, ctx, catalog);
    CHECK(r.ok);
    CHECK(!r.program.empty());
    CHECK_EQ(r.chain.size(), std::size_t{1});
}

NEXUS_TEST(composition_two_operations_chain) {
    ConceptualCompositionSolver solver;
    const auto& catalog = standard_catalog();
    ConceptualContext ctx;
    const auto intent = make_intent({OperationKind::Repeat, OperationKind::Output},
                                    {1, 5});
    const auto r = solver.solve(intent, ctx, catalog);
    CHECK(r.ok);
    CHECK(r.chain.size() >= 2);
    CHECK(!r.program.empty());
}

NEXUS_TEST(composition_empty_intent_fails_with_reason) {
    ConceptualCompositionSolver solver;
    const auto& catalog = standard_catalog();
    ConceptualContext ctx;
    DecomposedIntent intent;
    intent.raw = "vacio";
    const auto r = solver.solve(intent, ctx, catalog);
    CHECK(!r.ok);
    CHECK(!r.reason.empty());
}

NEXUS_TEST(composition_reports_rejected_combinations) {
    ConceptualCompositionSolver solver;
    const auto& catalog = standard_catalog();
    ConceptualContext ctx;
    // Dos Accumulate: la segunda categoría ya está usada, se rechaza.
    const auto intent = make_intent({OperationKind::Accumulate, OperationKind::Accumulate},
                                    {1, 10});
    const auto r = solver.solve(intent, ctx, catalog);
    CHECK(!r.rejected.empty());
}

NEXUS_TEST(composition_confidence_reflects_coverage) {
    ConceptualCompositionSolver solver;
    const auto& catalog = standard_catalog();
    ConceptualContext ctx;
    const auto intent = make_intent({OperationKind::Repeat}, {1, 3});
    const auto r = solver.solve(intent, ctx, catalog);
    CHECK(r.ok);
    CHECK(r.confidence > 0.9);
}

NEXUS_TEST(composition_respects_max_chain) {
    ConceptualCompositionSolver solver(1);
    const auto& catalog = standard_catalog();
    ConceptualContext ctx;
    const auto intent = make_intent({OperationKind::Repeat, OperationKind::Output},
                                    {1, 3});
    const auto r = solver.solve(intent, ctx, catalog);
    CHECK(r.chain.size() <= 1);
}

// ---------------------------------------------------------------------------
// Fase 6 — Integración: retrieval + decomposition + solver
// ---------------------------------------------------------------------------

NEXUS_TEST(integration_retrieval_feeds_solver) {
    AtomStore store;
    SemanticEngine sem(store);
    GeneralizationEngine gen(store);
    ConceptualRetrievalEngine retrieval;

    (void)sem.interpret("un numero es un valor");
    (void)sem.interpret("un par es un numero divisible por dos");

    SemanticFrame frame;
    const auto ctx = retrieval.retrieve("suma los numeros pares", frame, store, gen);

    ConceptualCompositionSolver solver;
    const auto& catalog = standard_catalog();
    IntentDecompositionEngine decomposer;
    const auto intent = decomposer.decompose("suma los numeros del 1 al 10");
    const auto r = solver.solve(intent, ctx, catalog);
    CHECK(r.ok);
    CHECK(!r.program.empty());
}

NEXUS_TEST(integration_full_pipeline_produces_valid_ast) {
    ConceptualCompositionSolver solver;
    const auto& catalog = standard_catalog();
    IntentDecompositionEngine decomposer;
    ConceptualContext ctx;

    const auto intent = decomposer.decompose("cuenta del 1 al 10");
    const auto r = solver.solve(intent, ctx, catalog);
    CHECK(r.ok);
    const auto report = abstract::validate(r.program);
    CHECK(report.ok);
}
