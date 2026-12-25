#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "domain_knowledge/code_pattern.hpp"

namespace nexus::domain {

// Un concepto de programación dentro de la ontología del dominio.
// `requires` son prerequisitos: sin ellos, el concepto no se entiende.
struct DomainConcept {
    std::string id;                      // "tipado_estatico"
    std::string display;                 // "Tipado estático"
    int level = 1;                       // 1=fundamento .. 4=avanzado
    Competence competence = Competence::Declare;
    std::vector<std::string> prereqs;   // prerequisitos (ids)
    std::vector<std::string> contrasts;  // opuestos / ejes distintos
    std::string note;                    // aclaración (ejes ortogonales, etc.)
};

// Resultado de auditar la ontología.
struct DomainAudit {
    bool ok = true;
    std::vector<std::string> cycles;           // ciclos en `requires`
    std::vector<std::string> orphans;          // nivel>1 sin prerequisitos
    std::vector<std::string> missing_prereqs;  // requiere algo inexistente
    std::vector<std::string> confusions;       // pares mal contrastados
};

// Ontología navegable del dominio de programación.
// No memoriza términos: construye el grafo de dependencias entre ellos.
class DomainOntology {
  public:
    // Carga los conceptos semilla (niveles 1-4) más los conceptos faltantes
    // que el corpus original no cubría (idempotencia, invariantes, CAP...).
    static DomainOntology with_seeds();

    void add(const DomainConcept& c);
    bool has(const std::string& id) const;
    const DomainConcept* find(const std::string& id) const;

    // Orden de aprendizaje: prerequisitos en orden topológico, sin el target.
    std::vector<std::string> learning_path(const std::string& target) const;

    // Qué prerequisitos faltan (no están en `known`).
    std::vector<std::string> gaps(const std::string& target,
                                  const std::vector<std::string>& known) const;

    // Conceptos de un nivel concreto.
    std::vector<std::string> at_level(int level) const;

    // Audita coherencia: ciclos, huérfanos, prereqs inexistentes, confusiones.
    DomainAudit audit() const;

    const std::vector<DomainConcept>& concepts() const { return concepts_; }
    std::size_t size() const { return concepts_.size(); }

  private:
    std::vector<DomainConcept> concepts_;

    void dfs_path(const std::string& id, std::vector<std::string>& out,
                  std::vector<std::string>& visiting) const;
};

}  // namespace nexus::domain
