#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "domain_knowledge/code_pattern.hpp"
#include "domain_knowledge/intent_mapper.hpp"

namespace nexus::domain {

// Una pieza de código generada, con trazabilidad total.
struct GeneratedCode {
    std::string code;
    std::string pattern_id;              // qué patrón se usó
    std::string language;
    std::vector<std::string> applied_concepts;  // conceptos que aplica
    std::vector<std::string> examples_from;     // de dónde salió el patrón
    double confidence = 0.0;
    bool verified = false;
    std::string verification_note;       // "no verificado: sin compilador"
    std::vector<std::string> warnings;
};

// Resultado de intentar generar: puede fallar limpiamente.
struct GenerationResult {
    bool ok = false;
    std::string reason;                  // por qué falló, si falló
    GeneratedCode best;
    std::vector<GeneratedCode> alternatives;
};

// Rellena los huecos ${SLOT} de un skeleton con valores del frame.
// No inventa estructura: solo sustituye slots conocidos.
class SlotFiller {
  public:
    // `values` mapea nombre de slot -> valor. Los slots no presentes se dejan
    // con un placeholder legible y se reportan en `unfilled`.
    static std::string fill(const std::string& skeleton,
                            const std::vector<std::string>& slots,
                            const std::vector<std::pair<std::string, std::string>>& values,
                            std::vector<std::string>& unfilled);
};

// Sintetiza código a partir de una intención + restricciones.
// Flujo: clasificar -> buscar patrones -> rellenar -> verificar -> elegir.
class CodeSynthesizer {
  public:
    explicit CodeSynthesizer(IntentMapper mapper);

    // Genera. `intent` es lenguaje natural; `language` filtra patrones.
    // `values` son los slots ya resueltos por el frame semántico.
    GenerationResult generate(
        const std::string& intent, Competence competence,
        const std::string& language,
        const std::vector<std::pair<std::string, std::string>>& values,
        const std::vector<CodePattern>& corpus) const;

    // Explica una generación: patrón, origen, conceptos. Trazabilidad.
    static std::string explain(const GeneratedCode& g);

    // Registra el resultado para aprendizaje (refuerza o debilita el mapeo).
    void feedback(const std::string& intent, const std::string& pattern_id, bool accepted);

    const IntentMapper& mapper() const { return mapper_; }

  private:
    IntentMapper mapper_;
};

}  // namespace nexus::domain
