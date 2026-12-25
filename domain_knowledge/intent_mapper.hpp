#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "domain_knowledge/code_pattern.hpp"

namespace nexus::domain {

// Mapeo aprendido entre una intención del usuario y los patrones de código
// que la resuelven. No es una tabla fija: cada uso exitoso refuerza el mapeo,
// cada corrección lo debilita. Mismo mecanismo que Rule (support/refutations).
struct IntentMapping {
    std::string intent_key;              // "crear componente contador"
    Competence competence = Competence::Abstract;
    std::string language;                // "tsx", "cpp", "py", ""
    std::vector<std::string> pattern_ids;  // candidatos ordenados por confianza
    std::size_t support = 0;
    std::size_t refutations = 0;
    double confidence = 0.5;

    // Recalcula la confianza con shrinkage (evita 1.0 con un solo acierto).
    void recompute_confidence();
};

// Conecta ProblemShape + Competence + lenguaje con patrones concretos.
// Aprende: register_success / register_failure ajustan support/refutations.
class IntentMapper {
  public:
    // Registra un mapeo inicial (semilla o aprendido de un corpus).
    void add_mapping(const IntentMapping& m);

    // Consulta: devuelve candidatos ordenados por confianza para una intención.
    // `intent_key` puede ser una frase libre; se normaliza y se busca el mapeo
    // cuya clave comparta más tokens.
    std::vector<IntentMapping> lookup(const std::string& intent_key,
                                      Competence competence,
                                      const std::string& language) const;

    // Refuerza un mapeo tras una generación aceptada o que compiló.
    void register_success(const std::string& intent_key, const std::string& pattern_id);

    // Debilita un mapeo tras una corrección del usuario.
    void register_failure(const std::string& intent_key, const std::string& pattern_id);

    // Semillas conocidas: mapeos evidentes que no necesitan aprendizaje.
    static IntentMapper with_seeds();

    const std::vector<IntentMapping>& mappings() const { return mappings_; }

  private:
    std::vector<IntentMapping> mappings_;

    static std::string normalize(const std::string& s);
    static std::size_t token_overlap(const std::string& a, const std::string& b);
};

}  // namespace nexus::domain
