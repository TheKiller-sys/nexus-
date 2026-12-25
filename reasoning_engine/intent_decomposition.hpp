#pragma once

// IntentDecompositionEngine — convierte una intención en un problema estructurado.
//
// El problema que resuelve: hoy ProblemSolver clasifica por patrones léxicos y
// elige un shape completo. Eso no permite componer: una intención nueva que
// combine operaciones no encaja en ningún shape existente.
//
// Este motor NO elige solución. Descompone la intención en sus partes:
//   - objetivo (qué se quiere lograr)
//   - entidades (sobre qué se opera)
//   - operaciones (qué hay que hacer, en orden)
//   - restricciones (qué no se puede hacer)
//   - salidas esperadas (qué debe producirse)
//   - faltantes (qué no se pudo determinar)
//
// La descomposición es por tabla de verbos y sustantivos, no por LLM. Un verbo
// desconocido no se inventa: va a `missing`.

#include <string>
#include <vector>

namespace nexus::reasoning {

/// Categoría operacional de un verbo de la intención. Mapea directamente a
/// ShapeCategory del catálogo de shapes componibles.
enum class OperationKind {
    Unknown,
    Input,       // "lee", "recibe", "pide", "entrada"
    Transform,   // "multiplica", "convierte", "duplica", "transforma"
    Select,      // "filtra", "selecciona", "pares", "mayores"
    Repeat,      // "recorre", "cuenta", "itera", "del X al Y"
    Accumulate,  // "suma", "acumula", "total", "promedio"
    Output,      // "imprime", "muestra", "devuelve", "escribe"
    Compare,     // "compara", "si", "mayor que", "menor que"
};

[[nodiscard]] const char* to_string(OperationKind k) noexcept;

/// Una operación detectada en la intención, con la palabra que la activó.
struct DetectedOperation {
    OperationKind kind{OperationKind::Unknown};
    std::string trigger;      ///< palabra de la intención que la activó
    std::string detail;       ///< matiz ("pares", ">5", "del 1 al 10")
};

/// Intención descompuesta. Es la entrada del ConceptualCompositionSolver.
struct DecomposedIntent {
    std::string raw;                            ///< intención original
    std::string goal;                           ///< objetivo en una frase
    std::vector<std::string> entities;          ///< sobre qué se opera
    std::vector<DetectedOperation> operations;  ///< en el orden detectado
    std::vector<std::string> constraints;       ///< restricciones explícitas
    std::vector<std::string> expected_outputs;  ///< qué debe producirse
    std::vector<long long> numbers;             ///< números literales
    std::string language_hint;                  ///< "python", "javascript", ...
    std::vector<std::string> missing;           ///< qué no se pudo determinar

    /// Verdadero si hay al menos una operación reconocida.
    [[nodiscard]] bool actionable() const noexcept { return !operations.empty(); }
};

/// Motor de descomposición. Sin estado.
class IntentDecompositionEngine {
public:
    /// Descompone la intención. Nunca lanza; lo que no reconoce va a `missing`.
    [[nodiscard]] DecomposedIntent decompose(const std::string& intent) const;
};

/// Mapea un verbo a su categoría operacional. Expuesto para tests.
[[nodiscard]] OperationKind classify_verb(const std::string& verb) noexcept;

}  // namespace nexus::reasoning
