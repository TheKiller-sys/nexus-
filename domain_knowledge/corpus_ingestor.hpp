#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "domain_knowledge/code_decomposer.hpp"
#include "domain_knowledge/code_pattern.hpp"
#include "domain_knowledge/concept_schema.hpp"

namespace nexus::domain {

// Un ejemplo de código ingerido, con su descomposición verificada.
struct IngestedExample {
    std::string path;
    std::string language;
    DecomposedFile decomposition;
    std::vector<CodePattern> patterns;
    std::vector<std::string> schemas;   // ids de esquema que ejemplifica
    double quality = 0.0;               // 1.0 compila+test, 0.7 compila, 0.5 existe
    std::string quality_reason;
    bool accepted = false;              // false => no se guarda, se informa
};

// Informe de una ingesta completa. Los rechazos NO se descartan en silencio.
struct IngestionReport {
    std::string project;
    std::size_t files_scanned = 0;
    std::size_t accepted_full = 0;      // quality 1.0
    std::size_t accepted_partial = 0;   // quality 0.7
    std::size_t accepted_minimal = 0;   // quality 0.5
    std::size_t rejected = 0;
    std::vector<std::string> rejection_reasons;  // "path:linea - motivo"
    std::size_t patterns_extracted = 0;
    std::size_t units_decomposed = 0;
    std::size_t reconstructions_ok = 0;
    std::size_t reconstructions_failed = 0;

    std::string format() const;
};

// Ingesta un corpus de código: descompone, verifica reconstrucción, extrae
// patrones y liga a esquemas. Es el puente entre código real y conocimiento
// generalizable.
class CorpusIngestor {
  public:
    // Ingiere un archivo. `source` es el contenido; `path` la ruta de origen.
    IngestedExample ingest_file(const std::string& path, const std::string& source,
                                const std::string& language) const;

    // Ingiere un archivo desde disco.
    IngestedExample ingest_path(const std::string& path) const;

    // Ingiere un directorio completo, acumulando en `examples` y `patterns`.
    // `maxFiles` acota (0 = sin límite).
    IngestionReport ingest_directory(const std::string& project, const std::string& root,
                                     std::vector<IngestedExample>& examples,
                                     std::vector<CodePattern>& patterns,
                                     std::size_t maxFiles = 0) const;

    // Liga un ejemplo a los esquemas que ejemplifica según sus constructs.
    static void link_schemas(IngestedExample& ex);

    // Deduce lenguaje por extensión. "" si no es código.
    static std::string language_of(const std::string& path);
};

}  // namespace nexus::domain
