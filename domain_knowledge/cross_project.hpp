#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "domain_knowledge/code_pattern.hpp"
#include "domain_knowledge/schema_projector.hpp"

namespace nexus::domain {

// Un patrón reutilizable entre proyectos: dónde se observó, a qué lenguajes se
// puede proyectar, y cuántas veces funcionó.
struct ReusablePattern {
    std::string pattern_id;
    std::string source_language;
    std::vector<std::string> source_projects;
    std::vector<std::string> target_languages;
    std::vector<Projection> projections;
    std::size_t uses = 0;
    std::size_t successes = 0;
    std::size_t failures = 0;

    // Confianza efectiva: base del patrón ajustada por historial de uso.
    double effective_confidence(double base_quality) const;
};

// Resultado de auditar una proyección como cadena lógica.
struct ProjectionAudit {
    bool valid = true;
    std::vector<std::string> weak_links;          // eslabones sin justificar
    std::vector<std::string> unsupported_claims;  // afirmaciones sin evidencia
    std::string verdict;
};

// Gestiona la reutilización de conocimiento entre proyectos.
class CrossProjectReuse {
  public:
    // Registra un patrón observado en un proyecto.
    void register_pattern(const CodePattern& p, const std::string& project);

    // Añade una proyección al patrón. Si ya existe para ese lenguaje, la fusiona.
    void add_projection(const std::string& pattern_id, const Projection& proj);

    // Registra el resultado de reutilizar un patrón en otro proyecto.
    void register_use(const std::string& pattern_id, bool success);

    // Busca patrones reutilizables para una intención/competencia/lenguaje.
    // Devuelve los que tienen proyección al lenguaje o pueden derivarla.
    std::vector<ReusablePattern> find_reusable(Competence competence,
                                               const std::string& target_language) const;

    const std::vector<ReusablePattern>& patterns() const { return patterns_; }
    std::size_t size() const { return patterns_.size(); }

  private:
    std::vector<ReusablePattern> patterns_;
};

// Audita una proyección como cadena: esquema -> diferencias -> proyección.
// Una proyección sin diferencias pero con confianza alta es sospechosa.
class ProjectionAuditor {
  public:
    static ProjectionAudit audit(const Projection& p);
};

}  // namespace nexus::domain
