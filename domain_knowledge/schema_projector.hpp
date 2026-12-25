#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "domain_knowledge/concept_schema.hpp"

namespace nexus::domain {

// Una proyección de un esquema a un dominio destino. Es SIEMPRE una hipótesis:
// confidence < 1.0 y verified=false hasta que haya evidencia directa.
struct Projection {
    std::string id;                       // "lenguaje_de_programacion->typescript"
    std::string source_schema;            // id del esquema origen
    std::string target_domain;            // "typescript", "rust", "cpp"
    std::vector<SchemaSlot> projected_slots;
    std::vector<std::string> differences; // qué cambia y por qué
    std::vector<std::string> unknown;     // qué no se sabe del dominio destino
    std::string rationale;                // cadena de derivación
    double confidence = 0.0;
    bool verified = false;
    std::size_t confirmations = 0;
    std::size_t refutations = 0;
};

// Proyecta un esquema aprendido en un dominio a otro dominio distinto.
// No inventa: si no conoce el dominio destino, devuelve proyección parcial.
class SchemaProjector {
  public:
    // Proyecta `schema` a `target_domain`. `known_target_facts` es lo que NEXUS
    // ya sabe del dominio destino (pares atributo->valor). Sin hechos, la
    // proyección solo copia slots invariantes y marca el resto como desconocido.
    Projection project(const ConceptSchema& schema, const std::string& target_domain,
                       const std::vector<std::pair<std::string, std::string>>&
                           known_target_facts = {}) const;

    // Marca una proyección como confirmada por evidencia directa.
    static void confirm(Projection& p);

    // Registra un contraejemplo: baja la confianza y añade la excepción al
    // esquema origen.
    static void refute(Projection& p, ConceptSchema& schema, const std::string& reason);

    // Formatea la proyección para consola (con diferencias y confianza).
    static std::string format(const Projection& p);
};

}  // namespace nexus::domain
