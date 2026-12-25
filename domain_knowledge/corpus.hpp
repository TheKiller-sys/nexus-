#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "domain_knowledge/code_pattern.hpp"
#include "domain_knowledge/error_pattern.hpp"

namespace nexus::domain {

// Resumen de lo que se ingirió de un proyecto.
struct CorpusReport {
    std::string project;                     // "barber-shop-3de070"
    std::size_t files_scanned = 0;
    std::size_t files_skipped = 0;
    std::size_t patterns_found = 0;
    std::size_t errors_found = 0;
    std::vector<std::string> skipped_reasons;  // por qué se saltó un archivo
    std::vector<std::string> failed_patterns;  // patrones que no verificaron
};

// Recorre un árbol de proyecto y extrae patrones de código y errores.
// No ejecuta nada: lee archivos y parsea texto.
class CorpusLoader {
  public:
    // Extensiones que se consideran código. Todo lo demás se salta.
    static bool is_code_file(const std::string& path);

    // Deduce el lenguaje a partir de la extensión. "" si no se reconoce.
    static std::string language_of(const std::string& path);

    // Carga un proyecto completo. `root` es la ruta absoluta al proyecto.
    // `maxFiles` acota el recorrido (0 = sin límite).
    CorpusReport load_project(const std::string& project,
                              const std::string& root,
                              std::vector<CodePattern>& patterns,
                              std::vector<ErrorPattern>& errors,
                              std::size_t maxFiles = 0) const;

    // Carga un archivo suelto y añade sus patrones a `patterns`.
    // Devuelve cuántos patrones se extrajeron.
    std::size_t load_file(const std::string& path, std::vector<CodePattern>& patterns,
                          std::vector<ErrorPattern>& errors) const;

    // Fusiona `incoming` en `patterns` deduplicando por firma estructural.
    static void merge_into(std::vector<CodePattern>& patterns,
                           const std::vector<CodePattern>& incoming);

    // Fusiona errores deduplicando por id, acumulando ocurrencias.
    static void merge_errors(std::vector<ErrorPattern>& errors,
                             const std::vector<ErrorPattern>& incoming);
};

}  // namespace nexus::domain
