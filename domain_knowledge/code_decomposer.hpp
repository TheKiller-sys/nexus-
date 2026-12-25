#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace nexus::domain {

// Nivel de una unidad de código. De archivo a línea.
enum class CodeUnitKind {
    File,
    Module,
    Import,
    TypeDecl,
    ClassDecl,
    FunctionDecl,
    Block,
    Statement,
    Expression,
    Literal,
    Identifier,
    Comment
};

inline const char* code_unit_kind_name(CodeUnitKind k) {
    switch (k) {
        case CodeUnitKind::File:         return "file";
        case CodeUnitKind::Module:       return "module";
        case CodeUnitKind::Import:       return "import";
        case CodeUnitKind::TypeDecl:     return "type";
        case CodeUnitKind::ClassDecl:    return "class";
        case CodeUnitKind::FunctionDecl: return "function";
        case CodeUnitKind::Block:        return "block";
        case CodeUnitKind::Statement:    return "statement";
        case CodeUnitKind::Expression:   return "expression";
        case CodeUnitKind::Literal:      return "literal";
        case CodeUnitKind::Identifier:   return "identifier";
        case CodeUnitKind::Comment:      return "comment";
    }
    return "unknown";
}

// Una unidad descompuesta. Guarda el texto exacto y su span de líneas para
// poder reconstruir el archivo byte a byte.
struct CodeUnit {
    CodeUnitKind kind = CodeUnitKind::Statement;
    std::string language;
    std::string source_text;         // texto exacto de la unidad
    std::size_t line_start = 0;      // 1-based
    std::size_t line_end = 0;        // 1-based, inclusive
    std::string structural_signature;  // forma abstracta (sin nombres ni literales)
    std::string construct;           // "guard_clause", "class_definition", ...
    bool nested = false;             // true = sub-construct dentro de un bloque
};

// Archivo descompuesto con verificación de reconstrucción.
struct DecomposedFile {
    std::string path;
    std::string language;
    std::size_t line_count = 0;
    std::vector<CodeUnit> units;
    std::string original_hash;
    std::string reconstruction_hash;
    bool reconstruction_verified = false;
    std::string failure_reason;      // por qué no se pudo descomponer
};

// Descompone código en unidades con significado, de archivo a línea.
// No es un parser completo: es un descomponedor estructural por líneas y
// bloques, suficiente para reconstruir y extraer firmas.
class CodeDecomposer {
  public:
    // Descompone `source` y verifica que la reconstrucción coincide.
    DecomposedFile decompose(const std::string& language, const std::string& source,
                             const std::string& path) const;

    // Reconstruye el archivo a partir de las unidades (orden por line_start).
    static std::string reconstruct(const DecomposedFile& file);

    // Firma estructural: sustituye identificadores y literales por marcadores.
    static std::string signature_of(const std::string& line, const std::string& language);

    // Hash estable (FNV-1a 64) para comparar sin depender de criptografía.
    static std::string hash_of(const std::string& text);
};

}  // namespace nexus::domain
