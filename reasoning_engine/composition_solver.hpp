#pragma once

// ConceptualCompositionSolver — une recuperación, descomposición y shapes.
//
// El problema que resuelve: hoy ProblemSolver elige UN shape del catálogo y
// produce un AST completo. Eso no compone: una intención que combine varias
// operaciones no encaja en ningún shape aislado.
//
// Este solver hace el flujo del plan §5:
//   1. Descompone la intención en operaciones (IntentDecompositionEngine).
//   2. Consulta el grafo (ConceptualContext ya recuperado).
//   3. Mapea cada operación a shapes del catálogo.
//   4. Encadena shapes compatibles (can_connect) con backtracking acotado.
//   5. Materializa cada shape y fusiona los ASTs.
//   6. Declara qué rechazó y con qué confianza.
//
// Lo que NO hace: no inventa shapes. Si una operación no tiene shape
// compatible, la cadena no se forma y se declara en `rejected`.

#include "domain_knowledge/composable_shape.hpp"
#include "domain_knowledge/abstract_program.hpp"
#include "reasoning_engine/conceptual_retrieval.hpp"
#include "reasoning_engine/intent_decomposition.hpp"

#include <optional>
#include <string>
#include <vector>

namespace nexus::reasoning {

/// Un paso de la solución: qué shape se usó y con qué binding.
struct SolutionStep {
    std::string shape_id;
    domain::composable::ShapeCategory category{
        domain::composable::ShapeCategory::Transform};
    domain::composable::Binding binding;
};

/// Resultado de componer una solución.
struct CompositionResult {
    bool ok{false};
    abstract::AbstractProgram program;
    std::vector<SolutionStep> chain;      ///< shapes usados, en orden
    std::vector<std::string> evidence;    ///< conceptos del grafo que participaron
    std::vector<std::string> rejected;    ///< combinaciones descartadas y por qué
    std::string reason;                   ///< por qué falló, si falló
    double confidence{0.0};
};

/// Solver composicional. Sin estado propio: recibe catálogo y contexto.
class ConceptualCompositionSolver {
public:
    /// Máximo de shapes en una cadena. Acota el backtracking.
    explicit ConceptualCompositionSolver(std::size_t max_chain = 4)
        : max_chain_(max_chain) {}

    /// Compone una solución. Si no hay cadena válida, ok=false con reason.
    [[nodiscard]] CompositionResult solve(
        const DecomposedIntent& intent,
        const ConceptualContext& context,
        const domain::composable::ShapeCatalog& catalog) const;

private:
    std::size_t max_chain_;
};

/// Mapea una categoría operacional a las categorías de shape candidatas.
/// Expuesto para tests.
[[nodiscard]] std::vector<domain::composable::ShapeCategory>
shape_categories_for(OperationKind kind);

}  // namespace nexus::reasoning
