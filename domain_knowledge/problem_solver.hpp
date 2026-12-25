#pragma once

// ProblemSolver — convierte una intención en lenguaje natural a un
// AbstractProgram (AST independiente de lenguaje).
//
// Aquí vive la SEMÁNTICA. El solver no sabe nada de sintaxis: no emite `;`,
// ni `{}`, ni `:`. Solo construye estructura.
//
// Estrategia: catálogo de shapes. Cada shape reconoce una forma de problema
// (contar un rango, condicional de salida, definir función, etc.) y produce
// un esqueleto de AST con huecos que se rellenan con los roles del frame
// semántico y con números/strings extraídos de la intención.
//
// Lo que NO hace: no es un LLM. Una intención fuera del catálogo devuelve
// nullopt. Es preferible declarar ignorancia a inventar estructura.

#include <optional>
#include <string>
#include <vector>

#include "domain_knowledge/abstract_program.hpp"

namespace nexus::reasoning {
struct ConceptualContext;
}

namespace nexus::domain {

// Formas de problema reconocidas. Cada una tiene un esqueleto de AST.
enum class ProblemShape {
    Unknown,
    CountRange,        // "contar del 1 al 10", "del 0 al 5"
    ConditionalOutput, // "si x > 0 imprime positivo"
    FunctionDef,       // "funcion que sume a y b"
    ReadAndBranch,     // "lee entrada y di si es par/positivo"
    Accumulate,        // "suma los numeros del 1 al 100"
    SearchInList,      // "busca x en la lista"
    MapList,           // "multiplica cada elemento por 2"
    FilterList,        // "filtra los mayores que 5"
};

[[nodiscard]] const char* to_string(ProblemShape s) noexcept;

// Datos que el solver extrae de la intención antes de elegir shape.
struct IntentFacts {
    std::string raw;                 // intención original
    std::vector<long long> numbers;  // números encontrados, en orden
    std::vector<std::string> identifiers;  // palabras que parecen variables
    std::string language_hint;       // "python", "javascript", "cpp", ""
    std::string condition_op;        // ">", "<", "==", "!=", "" si no hay
    std::string compared_to;         // valor a la derecha de la condición
    std::string output_text;         // texto entre comillas o tras "imprime"
    std::string function_name;       // nombre inferido para FunctionDef
    std::vector<std::string> param_names;  // parámetros inferidos
};

// Extrae hechos de una intención sin decidir todavía qué shape es.
[[nodiscard]] IntentFacts extract_facts(const std::string& intent);

// Clasifica la intención en un shape. Devuelve Unknown si no encaja en
// ninguno; el llamador debe tratar eso como "no sé resolverlo".
[[nodiscard]] ProblemShape classify_intent(const std::string& intent);

// Resultado de resolver una intención.
struct SolveResult {
    bool ok{false};
    ProblemShape shape{ProblemShape::Unknown};
    abstract::AbstractProgram program;
    std::string reason;  // por qué falló, si falló
};

// Resuelve la intención. Si el shape es reconocido y el AST valida, ok=true.
// Si no, ok=false con reason explicando qué falta.
[[nodiscard]] SolveResult solve(const std::string& intent);

// Resuelve forzando un shape concreto. Útil para tests y para cuando el
// clasificador de NEXUS ya decidió el shape por otra vía.
[[nodiscard]] SolveResult solve_as(ProblemShape shape, const IntentFacts& facts);

// Resuelve usando el contexto conceptual recuperado del grafo. El contexto
// aporta dos cosas que la intención sola no da:
//   - role_bindings: conceptos del store que parametrizan los huecos del shape
//   - missing: roles que no resolvieron; si falta un rol crítico, se rechaza
//     con motivo en vez de inventar valores por defecto.
//
// Si el contexto está vacío, se comporta como solve(intent).
[[nodiscard]] SolveResult solve_with_context(const std::string& intent,
                                             const reasoning::ConceptualContext& ctx);

}  // namespace nexus::domain
