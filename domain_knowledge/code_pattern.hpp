#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace nexus::domain {

// Competencia: qué permite HACER un concepto o patrón.
// Conecta el vocabulario con la acción, no solo con el tema.
enum class Competence {
    Declare,      // variables, tipos, constantes
    Control,      // condicionales, bucles, flujo
    Abstract,     // funciones, clases, interfaces
    Organize,     // módulos, paquetes, capas
    Persist,      // bases de datos, ficheros, caché
    Communicate,  // HTTP, sockets, APIs
    Concurrent,   // hilos, async, locks
    Verify,       // tests, assertions, validación
    Secure,       // auth, cifrado, sanitización
    Optimize      // caching, profiling, complejidad
};

inline const char* competence_name(Competence c) {
    switch (c) {
        case Competence::Declare:     return "declare";
        case Competence::Control:     return "control";
        case Competence::Abstract:    return "abstract";
        case Competence::Organize:    return "organize";
        case Competence::Persist:     return "persist";
        case Competence::Communicate: return "communicate";
        case Competence::Concurrent:  return "concurrent";
        case Competence::Verify:      return "verify";
        case Competence::Secure:      return "secure";
        case Competence::Optimize:    return "optimize";
    }
    return "unknown";
}

// Un patrón de código extraído de un corpus real.
// El skeleton contiene huecos ${SLOT} que el sintetizador rellena.
struct CodePattern {
    std::string id;                      // "react_client_component"
    std::string language;                // "tsx", "ts", "js", "cpp", "py"
    std::string construct;               // "component", "hook", "class", "loop"
    std::string skeleton;                // estructura con ${SLOTS}
    std::vector<std::string> slots;      // nombres de huecos
    std::vector<Competence> competences; // qué permite hacer
    std::vector<std::string> examples;   // "proyecto:archivo:linea"
    std::size_t frequency = 0;
    double quality = 0.5;                // 1.0 compila+tests, 0.5 solo existe
    bool verified = false;               // si pasó verificación de sintaxis
};

// Extrae patrones de una fuente de código. Heurístico, no AST completo:
// busca firmas reconocibles y cuenta ocurrencias.
class PatternExtractor {
  public:
    // Extrae de un archivo individual. `source` = contenido, `origin` = ruta.
    std::vector<CodePattern> from_source(const std::string& language,
                                         const std::string& source,
                                         const std::string& origin) const;

    // Fusiona dos patrones con la misma firma estructural (mismo language+construct).
    static void merge(CodePattern& into, const CodePattern& other);

    // Firma estructural para deduplicar.
    static std::string signature(const CodePattern& p);
};

}  // namespace nexus::domain
