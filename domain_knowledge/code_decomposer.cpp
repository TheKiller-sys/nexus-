#include "domain_knowledge/code_decomposer.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <sstream>

namespace nexus::domain {

namespace {

std::vector<std::string> split_lines(const std::string& src) {
    std::vector<std::string> out;
    std::istringstream is(src);
    std::string line;
    while (std::getline(is, line)) out.push_back(line);
    return out;
}

std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool starts_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

bool contains(const std::string& s, const std::string& p) {
    return s.find(p) != std::string::npos;
}

// Cuenta llaves netas de una línea, ignorando las que están en strings o
// comentarios de línea. Suficiente para bloques C++/TS/JS.
int brace_delta(const std::string& line) {
    int delta = 0;
    bool in_str = false;
    char quote = 0;
    for (std::size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (in_str) {
            if (c == '\\') { ++i; continue; }
            if (c == quote) in_str = false;
            continue;
        }
        if (c == '"' || c == '\'') { in_str = true; quote = c; continue; }
        if (c == '/' && i + 1 < line.size() && line[i + 1] == '/') break;
        if (c == '{') ++delta;
        else if (c == '}') --delta;
    }
    return delta;
}

CodeUnitKind classify_line(const std::string& t, const std::string& language) {
    if (t.empty()) return CodeUnitKind::Statement;
    if (starts_with(t, "//") || starts_with(t, "#") || starts_with(t, "/*") ||
        starts_with(t, "*"))
        return CodeUnitKind::Comment;
    if (starts_with(t, "import ") || starts_with(t, "#include") || starts_with(t, "from "))
        return CodeUnitKind::Import;
    if (starts_with(t, "namespace ")) return CodeUnitKind::Module;
    if (starts_with(t, "class ") || starts_with(t, "struct ") ||
        starts_with(t, "interface ") || starts_with(t, "enum "))
        return CodeUnitKind::ClassDecl;
    if (starts_with(t, "export interface") || starts_with(t, "export type") ||
        starts_with(t, "type ") || starts_with(t, "using "))
        return CodeUnitKind::TypeDecl;
    if (starts_with(t, "def ") || starts_with(t, "function ") ||
        starts_with(t, "export function") || starts_with(t, "export default function") ||
        starts_with(t, "export async function") || starts_with(t, "async function"))
        return CodeUnitKind::FunctionDecl;
    if (starts_with(t, "if ") || starts_with(t, "if(") || starts_with(t, "for ") ||
        starts_with(t, "for(") || starts_with(t, "while ") || starts_with(t, "while(") ||
        starts_with(t, "return ") || starts_with(t, "try") || starts_with(t, "catch") ||
        starts_with(t, "switch ") || starts_with(t, "else"))
        return CodeUnitKind::Statement;
    // Firma de función: "tipo nombre(args) {" sin ser palabra clave de control.
    if (contains(t, ") {") || contains(t, "() {")) return CodeUnitKind::FunctionDecl;
    (void)language;
    return CodeUnitKind::Statement;
}

std::string construct_of(const std::string& t, CodeUnitKind kind) {
    if (kind == CodeUnitKind::Import) return "import";
    if (kind == CodeUnitKind::Module) return "namespace";
    if (kind == CodeUnitKind::ClassDecl) return "class_definition";
    if (kind == CodeUnitKind::TypeDecl) return "type_definition";
    if (kind == CodeUnitKind::Comment) return "comment";
    if (kind == CodeUnitKind::FunctionDecl) return "function_definition";
    // Statements con forma reconocible.
    if (starts_with(t, "if (") || starts_with(t, "if(")) {
        const bool has_return = contains(t, "return ") || contains(t, "return;") ||
                                contains(t, "return}") || contains(t, "return(");
        if (has_return && contains(t, "}")) return "guard_clause";
        return "conditional";
    }
    if (starts_with(t, "for (") || starts_with(t, "for(")) return "loop";
    if (starts_with(t, "while (") || starts_with(t, "while(")) return "loop";
    if (starts_with(t, "return ")) return "return_statement";
    if (starts_with(t, "try {")) return "try_block";
    if (starts_with(t, "catch")) return "catch_block";
    if (contains(t, "=") && contains(t, "(")) return "assignment_call";
    if (contains(t, "=")) return "assignment";
    return "statement";
}

}  // namespace

std::string CodeDecomposer::hash_of(const std::string& text) {
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : text) {
        h ^= static_cast<std::uint64_t>(c);
        h *= 1099511628211ULL;
    }
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(h));
    return std::string(buf);
}

std::string CodeDecomposer::signature_of(const std::string& line,
                                         const std::string& language) {
    (void)language;
    std::string out;
    std::size_t i = 0;
    while (i < line.size()) {
        char c = line[i];
        unsigned char u = static_cast<unsigned char>(c);
        if (std::isalpha(u) || c == '_') {
            std::size_t j = i;
            while (j < line.size() &&
                   (std::isalnum(static_cast<unsigned char>(line[j])) || line[j] == '_'))
                ++j;
            const std::string word = line.substr(i, j - i);
            // Palabras clave se conservan; identificadores se abstraen.
            static const char* kws[] = {"if", "else", "for", "while", "return",
                                        "class", "struct", "namespace", "template",
                                        "const", "auto", "void", "int", "bool",
                                        "double", "float", "char", "true", "false",
                                        "nullptr", "def", "import", "from", "export",
                                        "async", "await", "function", "type",
                                        "interface", "public", "private", "static"};
            bool is_kw = false;
            for (const char* k : kws) {
                if (word == k) { is_kw = true; break; }
            }
            out += is_kw ? word : "ident";
            i = j;
        } else if (std::isdigit(u)) {
            while (i < line.size() && (std::isdigit(static_cast<unsigned char>(line[i])) ||
                                       line[i] == '.'))
                ++i;
            out += "literal";
        } else if (c == '"' || c == '\'') {
            char q = c;
            ++i;
            while (i < line.size() && line[i] != q) {
                if (line[i] == '\\') ++i;
                ++i;
            }
            if (i < line.size()) ++i;
            out += "str";
        } else if (std::isspace(u)) {
            if (!out.empty() && out.back() != ' ') out.push_back(' ');
            ++i;
        } else {
            out.push_back(c);
            ++i;
        }
    }
    return trim(out);
}

DecomposedFile CodeDecomposer::decompose(const std::string& language,
                                         const std::string& source,
                                         const std::string& path) const {
    DecomposedFile file;
    file.path = path;
    file.language = language;
    file.original_hash = hash_of(source);

    if (source.empty()) {
        file.failure_reason = "archivo vacío";
        return file;
    }

    const auto lines = split_lines(source);
    file.line_count = lines.size();

    // Estrategia: agrupar líneas en unidades. Una unidad abarca desde su línea
    // inicial hasta que el balance de llaves vuelve a cero (o una sola línea si
    // no abre bloque). Para Python se usa indentación.
    std::size_t i = 0;
    while (i < lines.size()) {
        CodeUnit u;
        u.language = language;
        u.line_start = i + 1;
        const std::string t = trim(lines[i]);
        u.kind = classify_line(t, language);
        u.construct = construct_of(t, u.kind);
        u.structural_signature = signature_of(lines[i], language);

        if (language == "py") {
            // Bloque por indentación: la unidad es la línea y sus continuaciones
            // con indentación mayor.
            std::size_t base_indent = lines[i].find_first_not_of(" \t");
            if (base_indent == std::string::npos) base_indent = 0;
            std::size_t j = i + 1;
            while (j < lines.size()) {
                const std::string& l = lines[j];
                std::size_t ind = l.find_first_not_of(" \t");
                if (ind == std::string::npos) { ++j; continue; }
                if (ind <= base_indent) break;
                ++j;
            }
            u.line_end = j;
            std::ostringstream body;
            for (std::size_t k = i; k < j; ++k) {
                if (k > i) body << '\n';
                body << lines[k];
            }
            u.source_text = body.str();
            i = j;
        } else {
            int delta = brace_delta(lines[i]);
            std::size_t j = i + 1;
            while (delta > 0 && j < lines.size()) {
                delta += brace_delta(lines[j]);
                ++j;
            }
            u.line_end = j;
            std::ostringstream body;
            for (std::size_t k = i; k < j; ++k) {
                if (k > i) body << '\n';
                body << lines[k];
            }
            u.source_text = body.str();
            i = j;
        }
        file.units.push_back(u);

        // Sub-constructs: las líneas internas de un bloque también se clasifican.
        // La unidad conserva todo el texto (para reconstruir), pero el bloque
        // expone las formas reconocibles que contiene, con su línea exacta.
        if (u.line_end > u.line_start + 1) {
            // u.line_start es 1-based; lines[] es 0-based. La cabecera de la
            // unidad (indice line_start-1) ya esta clasificada; el resto de
            // lineas internas se clasifican como sub-constructs.
            const std::size_t last = std::min(u.line_end, lines.size());
            for (std::size_t k = u.line_start; k < last; ++k) {
                const std::string inner = trim(lines[k]);
                if (inner.empty()) continue;
                const CodeUnitKind ik = classify_line(inner, language);
                if (ik == CodeUnitKind::Statement || ik == CodeUnitKind::Comment) {
                    const std::string c = construct_of(inner, ik);
                    if (c == "guard_clause" || c == "conditional" || c == "loop" ||
                        c == "return_statement" || c == "try_block") {
                        CodeUnit sub;
                        sub.language = language;
                        sub.kind = ik;
                        sub.construct = c;
                        sub.source_text = lines[k];
                        sub.line_start = k + 1;
                        sub.line_end = k + 1;
                        sub.structural_signature = signature_of(lines[k], language);
                        sub.nested = true;
                        file.units.push_back(sub);
                    }
                }
            }
        }
    }

    // Verificación: reconstruir uniendo con '\n'. getline descarta el '\n' final,
    // así que comparamos contra el original sin su último salto si lo hubiera.
    std::string rebuilt = reconstruct(file);
    std::string original_cmp = source;
    if (!original_cmp.empty() && original_cmp.back() == '\n') original_cmp.pop_back();
    file.reconstruction_hash = hash_of(rebuilt);
    file.reconstruction_verified = (rebuilt == original_cmp);
    if (!file.reconstruction_verified) {
        file.failure_reason = "reconstrucción no coincide con el original";
    }
    return file;
}

std::string CodeDecomposer::reconstruct(const DecomposedFile& file) {
    std::vector<const CodeUnit*> ordered;
    ordered.reserve(file.units.size());
    for (const auto& u : file.units) {
        if (!u.nested) ordered.push_back(&u);
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const CodeUnit* a, const CodeUnit* b) {
                  return a->line_start < b->line_start;
              });
    std::ostringstream os;
    bool first = true;
    for (const auto* u : ordered) {
        if (!first) os << '\n';
        os << u->source_text;
        first = false;
    }
    return os.str();
}

}  // namespace nexus::domain
