#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace nexus::domain {

// Un patrón de error: síntoma observable -> causa raíz -> remedio.
// Distinto de CodePattern: esto enseña a DIAGNOSTICAR, no a escribir.
struct ErrorPattern {
    std::string id;                     // "eslint_missing_ts_parser"
    std::string symptom;                // "Parsing error: Unexpected token {"
    std::string root_cause;             // "ESLint usa espree, no el parser de TS"
    std::vector<std::string> signals;   // qué mirar para confirmarlo
    std::vector<std::string> remedies;  // cómo se arregla
    std::vector<std::string> examples;  // "proyecto:archivo:linea"
    std::size_t occurrences = 0;
    double confidence = 0.5;
};

// Extrae ErrorPattern de logs de build, typecheck y package.json.
// No ejecuta nada: parsea texto ya capturado.
class ErrorPatternExtractor {
  public:
    // De la salida de `next build` / `npm run build`.
    std::vector<ErrorPattern> from_build_log(const std::string& log) const;

    // De la salida de `tsc --noEmit`.
    std::vector<ErrorPattern> from_typecheck_log(const std::string& log) const;

    // De un package.json: dependencias fantasma, versiones imposibles.
    std::vector<ErrorPattern> from_package_json(const std::string& json,
                                                const std::string& origin) const;

    // De un .eslintrc.json + package.json: parser referenciado pero no instalado.
    std::vector<ErrorPattern> from_eslint_config(
        const std::string& eslintrc, const std::string& package_json,
        const std::string& origin) const;
};

}  // namespace nexus::domain
