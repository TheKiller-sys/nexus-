#include "domain_knowledge/error_pattern.hpp"

#include <cctype>
#include <sstream>

namespace nexus::domain {
namespace {

bool contains(const std::string& s, const std::string& p) {
    return s.find(p) != std::string::npos;
}

std::size_t count_occurrences(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return 0;
    std::size_t n = 0, pos = 0;
    while ((pos = hay.find(needle, pos)) != std::string::npos) {
        ++n;
        pos += needle.size();
    }
    return n;
}
// Extrae "archivo" de una línea de log tipo "./app/x.tsx" o "app/x.ts(3,5):".
[[maybe_unused]] std::string extract_origin(const std::string& line) {
    std::size_t a = line.find("app/");
    if (a == std::string::npos) a = line.find("components/");
    if (a == std::string::npos) a = line.find("lib/");
    if (a == std::string::npos) return {};
    std::size_t b = a;
    while (b < line.size() && !std::isspace(static_cast<unsigned char>(line[b])) &&
           line[b] != '(')
        ++b;
    return line.substr(a, b - a);
}

}  // namespace

std::vector<ErrorPattern> ErrorPatternExtractor::from_build_log(
    const std::string& log) const {
    std::vector<ErrorPattern> out;

    // EP1: ESLint sin parser de TypeScript.
    // Síntoma: "Parsing error: Unexpected token {" en archivos .tsx/.ts.
    const std::size_t parse_errors =
        count_occurrences(log, "Parsing error: Unexpected token");
    if (parse_errors > 0) {
        ErrorPattern ep;
        ep.id = "eslint_missing_ts_parser";
        ep.symptom = "Parsing error: Unexpected token { / < / :";
        ep.root_cause =
            "ESLint usa el parser por defecto (espree), que no entiende "
            "TypeScript ni JSX. Falta @typescript-eslint/parser instalado y "
            "referenciado en .eslintrc.";
        ep.signals = {
            "build-capture.log contiene 'Parsing error' repetido en cada .tsx",
            "aviso 'The Next.js plugin was not detected in your ESLint "
            "configuration'",
            "package.json no lista @typescript-eslint/parser en devDependencies",
            ".eslintrc referencia un parser que no está en node_modules"};
        ep.remedies = {
            "npm i -D @typescript-eslint/parser @typescript-eslint/eslint-plugin",
            "Añadir 'extends': ['next/core-web-vitals'] a .eslintrc.json",
            "Verificar con: npx eslint --print-config app/page.tsx | head"};
        ep.occurrences = parse_errors;
        ep.confidence = 0.95;
        out.push_back(std::move(ep));
    }

    // EP2: falta @types/react.
    if (contains(log, "no interface 'JSX.IntrinsicElements' exists") ||
        contains(log, "Could not find a declaration file for module 'react'")) {
        ErrorPattern ep;
        ep.id = "missing_react_types";
        ep.symptom =
            "TS7016: Could not find a declaration file for module 'react' + "
            "TS7026: JSX element implicitly has type 'any'";
        ep.root_cause =
            "@types/react y @types/react-dom no están instalados en "
            "node_modules (devDependencies omitidas o instalación incompleta).";
        ep.signals = {
            "node_modules/@types/react no existe",
            "package.json tiene @types/react en devDependencies",
            "typecheck-report.log lleno de TS7016 y TS7026"};
        ep.remedies = {
            "npm install (sin --omit=dev)",
            "Comprobar: ls node_modules/@types/react",
            "Borrar node_modules + package-lock.json y reinstalar"};
        ep.occurrences = count_occurrences(log, "TS7026");
        ep.confidence = 0.9;
        out.push_back(std::move(ep));
    }

    // EP3: falta el plugin de Next en ESLint.
    if (contains(log, "The Next.js plugin was not detected")) {
        ErrorPattern ep;
        ep.id = "next_eslint_plugin_missing";
        ep.symptom = "Warn: The Next.js plugin was not detected in ESLint";
        ep.root_cause =
            ".eslintrc no extiende 'next/core-web-vitals' ni 'next'.";
        ep.signals = {".eslintrc.json sin campo 'extends'",
                      "eslint-config-next en devDependencies pero no usado"};
        ep.remedies = {"Añadir 'extends': ['next/core-web-vitals']",
                       "Reiniciar el build"};
        ep.occurrences = 1;
        ep.confidence = 0.9;
        out.push_back(std::move(ep));
    }

    return out;
}

std::vector<ErrorPattern> ErrorPatternExtractor::from_typecheck_log(
    const std::string& log) const {
    std::vector<ErrorPattern> out;

    if (contains(log, "TS7016") || contains(log, "TS7026")) {
        ErrorPattern ep;
        ep.id = "missing_react_types";
        ep.symptom = "TS7016 / TS7026 en archivos .tsx";
        ep.root_cause = "@types/react ausente en node_modules.";
        ep.signals = {"node_modules/@types/react no existe"};
        ep.remedies = {"npm install completo"};
        ep.occurrences = count_occurrences(log, "TS70");
        ep.confidence = 0.9;
        out.push_back(std::move(ep));
    }

    if (contains(log, "TS2307")) {
        ErrorPattern ep;
        ep.id = "module_resolution_failure";
        ep.symptom = "TS2307: Cannot find module";
        ep.root_cause =
            "moduleResolution o paths mal configurados en tsconfig.json.";
        ep.signals = {"tsconfig sin 'paths' o con baseUrl incorrecto",
                      "import con alias @/ sin mapear"};
        ep.remedies = {"Añadir baseUrl + paths al tsconfig",
                       "Verificar que el módulo existe en node_modules"};
        ep.occurrences = count_occurrences(log, "TS2307");
        ep.confidence = 0.85;
        out.push_back(std::move(ep));
    }

    if (contains(log, "TS2322")) {
        ErrorPattern ep;
        ep.id = "type_assignment_mismatch";
        ep.symptom = "TS2322: Type X is not assignable to type Y";
        ep.root_cause =
            "Contrato de tipos roto: un valor no cumple el tipo declarado.";
        ep.signals = {"el error apunta a una asignación concreta",
                      "suele venir de un cambio de interfaz no propagado"};
        ep.remedies = {"Alinear la interfaz con el uso real",
                       "Usar un tipo más estrecho o un guard"};
        ep.occurrences = count_occurrences(log, "TS2322");
        ep.confidence = 0.8;
        out.push_back(std::move(ep));
    }

    return out;
}

std::vector<ErrorPattern> ErrorPatternExtractor::from_package_json(
    const std::string& json, const std::string& origin) const {
    std::vector<ErrorPattern> out;

    // Dependencias fantasma conocidas (nombres que no son paquetes reales
    // o que colisionan con builtins de Node).
    struct Ghost {
        const char* name;
        const char* reason;
    };
    const Ghost ghosts[] = {
        {"\"resolve\":", "colisiona con el builtin 'resolve' de Node"},
        {"\"t\":", "paquete 't' de 2013, sin relación con el proyecto"},
        {"\"lucide-react\": \"^1.", "versión 1.x no existe; lucide-react va por 0.x"},
    };
    for (const auto& g : ghosts) {
        if (contains(json, g.name)) {
            ErrorPattern ep;
            ep.id = "ghost_dependency";
            ep.symptom = std::string("dependencia sospechosa: ") + g.name;
            ep.root_cause = g.reason;
            ep.signals = {"npm ls devuelve 'invalid' o 'missing'",
                          "npm install falla o instala algo no previsto"};
            ep.remedies = {"Quitar la dependencia del package.json",
                           "npm ls --depth=0 para listar el árbol real"};
            ep.examples = {origin};
            ep.occurrences = 1;
            ep.confidence = 0.7;
            out.push_back(std::move(ep));
        }
    }

    return out;
}

std::vector<ErrorPattern> ErrorPatternExtractor::from_eslint_config(
    const std::string& eslintrc, const std::string& package_json,
    const std::string& origin) const {
    std::vector<ErrorPattern> out;

    const bool refs_ts_parser = contains(eslintrc, "@typescript-eslint/parser");
    const bool has_extend = contains(eslintrc, "\"extends\"");
    const bool pkg_has_parser =
        contains(package_json, "@typescript-eslint/parser");

    if (refs_ts_parser && !pkg_has_parser) {
        ErrorPattern ep;
        ep.id = "eslint_references_missing_parser";
        ep.symptom =
            ".eslintrc declara @typescript-eslint/parser pero no está en "
            "package.json";
        ep.root_cause =
            "El parser se referencia pero nunca se instala. ESLint cae al "
            "parser por defecto y falla con 'Unexpected token'.";
        ep.signals = {"grep @typescript-eslint/parser package.json devuelve vacío",
                      "node_modules/@typescript-eslint no existe"};
        ep.remedies = {
            "npm i -D @typescript-eslint/parser @typescript-eslint/eslint-plugin",
            "O sustituir por extends: ['next/core-web-vitals']"};
        ep.examples = {origin};
        ep.occurrences = 1;
        ep.confidence = 0.95;
        out.push_back(std::move(ep));
    }

    if (!has_extend && !eslintrc.empty()) {
        ErrorPattern ep;
        ep.id = "eslint_no_extends";
        ep.symptom = ".eslintrc sin campo 'extends'";
        ep.root_cause =
            "Sin preset base, ESLint no aplica las reglas de Next ni de TS.";
        ep.signals = {"build emite 'Next.js plugin was not detected'"};
        ep.remedies = {"Añadir 'extends': ['next/core-web-vitals']"};
        ep.examples = {origin};
        ep.occurrences = 1;
        ep.confidence = 0.8;
        out.push_back(std::move(ep));
    }

    return out;
}

}  // namespace nexus::domain
