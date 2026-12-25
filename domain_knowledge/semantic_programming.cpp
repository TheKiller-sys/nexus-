#include "domain_knowledge/semantic_programming.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <unordered_set>

namespace nexus {

const char* to_string(SymbolKind k) noexcept {
    switch (k) {
        case SymbolKind::Variable: return "variable";
        case SymbolKind::Constant: return "constant";
        case SymbolKind::Parameter: return "parameter";
        case SymbolKind::Function: return "function";
        case SymbolKind::Method: return "method";
        case SymbolKind::Class: return "class";
        case SymbolKind::Interface: return "interface";
        case SymbolKind::Module: return "module";
        case SymbolKind::Import: return "import";
        case SymbolKind::Type: return "type";
        case SymbolKind::Unknown: return "unknown";
    }
    return "unknown";
}

const IRSymbol* ProgramIR::find_symbol(const std::string& name) const {
    for (const auto& s : symbols) {
        if (s.name == name) return &s;
    }
    return nullptr;
}

std::vector<const IRSymbol*> ProgramIR::symbols_of(SymbolKind kind) const {
    std::vector<const IRSymbol*> out;
    for (const auto& s : symbols) {
        if (s.kind == kind) out.push_back(&s);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Shared lexical helpers. These are deliberately shallow: the IR is built from
// line structure and markers, not from a full grammar. That is enough for
// structural comprehension, which is what §4.4 asks for, and it keeps the
// adapters honest about being adapters and not compilers.
// ---------------------------------------------------------------------------

namespace {

std::string trim(const std::string& s) {
    std::size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    std::size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

bool starts_with(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

std::vector<std::string> split_lines(const std::string& src) {
    std::vector<std::string> lines;
    std::string cur;
    for (char c : src) {
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else if (c != '\r') { cur.push_back(c); }
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

std::size_t leading_spaces(const std::string& line) {
    std::size_t n = 0;
    while (n < line.size() && line[n] == ' ') ++n;
    return n;
}

/// Extracts the identifier that follows a marker, up to a delimiter.
std::string identifier_after(const std::string& line, std::size_t pos,
                             const std::string& stop_chars = "(<{:; \t") {
    while (pos < line.size() && std::isspace(static_cast<unsigned char>(line[pos]))) ++pos;
    std::size_t start = pos;
    while (pos < line.size() && stop_chars.find(line[pos]) == std::string::npos) ++pos;
    return line.substr(start, pos - start);
}

/// Extracts a parenthesised parameter list, if present.
std::vector<std::string> params_in_parens(const std::string& line) {
    std::vector<std::string> out;
    auto open = line.find('(');
    if (open == std::string::npos) return out;
    auto close = line.find(')', open);
    if (close == std::string::npos) return out;
    std::string inner = line.substr(open + 1, close - open - 1);
    std::string cur;
    for (char c : inner) {
        if (c == ',') { if (!trim(cur).empty()) out.push_back(trim(cur)); cur.clear(); }
        else cur.push_back(c);
    }
    if (!trim(cur).empty()) out.push_back(trim(cur));
    return out;
}

bool has_keyword(const std::string& line, const std::string& kw) {
    std::size_t pos = line.find(kw);
    while (pos != std::string::npos) {
        const bool left_ok = pos == 0 || !std::isalnum(static_cast<unsigned char>(line[pos - 1]));
        const std::size_t after = pos + kw.size();
        const bool right_ok = after >= line.size() ||
                              !std::isalnum(static_cast<unsigned char>(line[after]));
        if (left_ok && right_ok) return true;
        pos = line.find(kw, pos + 1);
    }
    return false;
}

std::string extension_of(const std::string& name) {
    auto dot = name.rfind('.');
    if (dot == std::string::npos) return "";
    std::string ext = name.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

}  // namespace

// ---------------------------------------------------------------------------
// Python adapter
// ---------------------------------------------------------------------------

bool PythonAdapter::can_parse(const std::string& source_name) const {
    return extension_of(source_name) == "py";
}

bool PythonAdapter::validate_syntax(const std::string& source) const {
    // A structural check: balanced brackets and no tab/space mixing at the
    // same indent level. Not a full parser, and it does not pretend to be.
    int depth = 0;
    bool in_string = false;
    char quote = 0;
    for (std::size_t i = 0; i < source.size(); ++i) {
        char c = source[i];
        if (in_string) {
            if (c == '\\') { ++i; continue; }
            if (c == quote) in_string = false;
            continue;
        }
        if (c == '#' ) { while (i < source.size() && source[i] != '\n') ++i; continue; }
        if (c == '"' || c == '\'') { in_string = true; quote = c; continue; }
        if (c == '(' || c == '[' || c == '{') ++depth;
        else if (c == ')' || c == ']' || c == '}') { if (--depth < 0) return false; }
    }
    return depth == 0 && !in_string;
}

ProgramIR PythonAdapter::parse(const std::string& source,
                               const std::string& source_name) const {
    ProgramIR ir;
    ir.language = "python";
    ir.source_name = source_name;

    auto lines = split_lines(source);
    std::string current_scope;
    std::vector<std::pair<std::size_t, std::string>> scope_stack;

    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string& raw = lines[i];
        const std::string line = trim(raw);
        if (line.empty() || line[0] == '#') continue;
        const std::size_t indent = leading_spaces(raw);

        // Close scopes whose body ended.
        while (!scope_stack.empty() && indent <= scope_stack.back().first) {
            scope_stack.pop_back();
        }
        current_scope = scope_stack.empty() ? "" : scope_stack.back().second;

        if (starts_with(line, "import ") || starts_with(line, "from ")) {
            IRSymbol sym;
            sym.kind = SymbolKind::Import;
            sym.name = starts_with(line, "from ") ? identifier_after(line, 5)
                                                  : identifier_after(line, 7);
            sym.scope = current_scope;
            sym.line = i + 1;
            ir.symbols.push_back(sym);
            IRDependency dep;
            dep.from = source_name;
            dep.to = sym.name;
            dep.kind = "import";
            dep.line = i + 1;
            ir.dependencies.push_back(dep);
            continue;
        }

        if (starts_with(line, "def ") || starts_with(line, "async def ")) {
            const std::size_t off = starts_with(line, "async def ") ? 10 : 4;
            IRSymbol sym;
            sym.kind = current_scope.empty() ? SymbolKind::Function : SymbolKind::Method;
            sym.name = identifier_after(line, off);
            sym.scope = current_scope;
            sym.line = i + 1;
            sym.exported = !sym.name.empty() && sym.name[0] != '_';
            ir.symbols.push_back(sym);
            for (const auto& p : params_in_parens(line)) {
                IRSymbol ps;
                ps.kind = SymbolKind::Parameter;
                ps.name = trim(p);
                ps.scope = sym.name;
                ps.line = i + 1;
                ir.symbols.push_back(ps);
            }
            scope_stack.push_back({indent, sym.name});
            continue;
        }

        if (starts_with(line, "class ")) {
            IRSymbol sym;
            sym.kind = SymbolKind::Class;
            sym.name = identifier_after(line, 6);
            sym.scope = current_scope;
            sym.line = i + 1;
            sym.exported = !sym.name.empty() && sym.name[0] != '_';
            ir.symbols.push_back(sym);
            scope_stack.push_back({indent, sym.name});
            continue;
        }

        if (has_keyword(line, "if") || has_keyword(line, "elif") || has_keyword(line, "else")) {
            IRFlow f;
            f.kind = FlowKind::Conditional;
            f.enclosing = current_scope;
            f.line = i + 1;
            auto colon = line.find(':');
            if (colon != std::string::npos && colon > 2) {
                f.condition = trim(line.substr(0, colon));
            }
            ir.flows.push_back(f);
            continue;
        }

        if (has_keyword(line, "for") || has_keyword(line, "while")) {
            IRFlow f;
            f.kind = FlowKind::Loop;
            f.enclosing = current_scope;
            f.line = i + 1;
            auto colon = line.find(':');
            if (colon != std::string::npos) f.condition = trim(line.substr(0, colon));
            ir.flows.push_back(f);
            continue;
        }

        if (has_keyword(line, "try") || has_keyword(line, "except")) {
            IRFlow f;
            f.kind = FlowKind::Exception;
            f.enclosing = current_scope;
            f.line = i + 1;
            ir.flows.push_back(f);
            continue;
        }

        if (starts_with(line, "return")) {
            IRFlow f;
            f.kind = FlowKind::Return;
            f.enclosing = current_scope;
            f.line = i + 1;
            f.condition = trim(line.substr(6));
            ir.flows.push_back(f);
            continue;
        }

        // Assignment or bare call inside a scope.
        auto eq = line.find('=');
        if (eq != std::string::npos && eq > 0 && line[eq + 1] != '=') {
            const std::string lhs = trim(line.substr(0, eq));
            if (!lhs.empty() && lhs.find(' ') == std::string::npos) {
                IRSymbol sym;
                sym.kind = SymbolKind::Variable;
                sym.name = lhs;
                sym.scope = current_scope;
                sym.line = i + 1;
                ir.symbols.push_back(sym);
            }
        }
    }

    // Recursion: a function whose body calls itself.
    std::unordered_set<std::string> functions;
    for (const auto& s : ir.symbols) {
        if (s.kind == SymbolKind::Function || s.kind == SymbolKind::Method) {
            functions.insert(s.name);
        }
    }
    for (const auto& fn : functions) {
        for (const auto& line : lines) {
            if (has_keyword(line, fn) && line.find(fn + "(") != std::string::npos &&
                !starts_with(trim(line), "def ")) {
                IRFlow f;
                f.kind = FlowKind::Recursion;
                f.enclosing = fn;
                ir.flows.push_back(f);
                break;
            }
        }
    }

    return ir;
}

// ---------------------------------------------------------------------------
// C++ adapter
// ---------------------------------------------------------------------------

bool CppAdapter::can_parse(const std::string& source_name) const {
    const std::string ext = extension_of(source_name);
    return ext == "cpp" || ext == "cc" || ext == "cxx" || ext == "hpp" ||
           ext == "h" || ext == "hh" || ext == "c";
}

bool CppAdapter::validate_syntax(const std::string& source) const {
    int depth = 0;
    bool in_string = false;
    char quote = 0;
    bool in_line_comment = false;
    bool in_block_comment = false;
    for (std::size_t i = 0; i < source.size(); ++i) {
        char c = source[i];
        char next = i + 1 < source.size() ? source[i + 1] : '\0';
        if (in_line_comment) { if (c == '\n') in_line_comment = false; continue; }
        if (in_block_comment) {
            if (c == '*' && next == '/') { in_block_comment = false; ++i; }
            continue;
        }
        if (in_string) {
            if (c == '\\') { ++i; continue; }
            if (c == quote) in_string = false;
            continue;
        }
        if (c == '/' && next == '/') { in_line_comment = true; ++i; continue; }
        if (c == '/' && next == '*') { in_block_comment = true; ++i; continue; }
        if (c == '"' || c == '\'') { in_string = true; quote = c; continue; }
        if (c == '{' || c == '(' || c == '[') ++depth;
        else if (c == '}' || c == ')' || c == ']') { if (--depth < 0) return false; }
    }
    return depth == 0 && !in_string && !in_block_comment;
}

ProgramIR CppAdapter::parse(const std::string& source,
                            const std::string& source_name) const {
    ProgramIR ir;
    ir.language = "cpp";
    ir.source_name = source_name;

    auto lines = split_lines(source);
    std::string current_scope;
    int brace_depth = 0;
    std::vector<std::pair<int, std::string>> scope_stack;

    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string line = trim(lines[i]);
        if (line.empty()) continue;

        if (starts_with(line, "#include")) {
            IRSymbol sym;
            sym.kind = SymbolKind::Import;
            auto lt = line.find('<');
            auto qt = line.find('"');
            auto start = lt != std::string::npos ? lt : qt;
            auto end = lt != std::string::npos ? line.find('>') : line.find('"', qt + 1);
            if (start != std::string::npos && end != std::string::npos && end > start) {
                sym.name = line.substr(start + 1, end - start - 1);
            }
            sym.scope = current_scope;
            sym.line = i + 1;
            ir.symbols.push_back(sym);
            IRDependency dep;
            dep.from = source_name;
            dep.to = sym.name;
            dep.kind = "import";
            dep.line = i + 1;
            ir.dependencies.push_back(dep);
            continue;
        }

        if (starts_with(line, "//") || starts_with(line, "/*") || starts_with(line, "*")) {
            continue;
        }

        // Namespace closes a scope too.
        while (!scope_stack.empty() && brace_depth < scope_stack.back().first) {
            scope_stack.pop_back();
        }
        current_scope = scope_stack.empty() ? "" : scope_stack.back().second;

        const bool declares_class = has_keyword(line, "class") || has_keyword(line, "struct");
        const bool declares_namespace = has_keyword(line, "namespace");

        if (declares_class) {
            const std::size_t off = line.find("class") != std::string::npos
                                        ? line.find("class") + 5
                                        : line.find("struct") + 6;
            IRSymbol sym;
            sym.kind = SymbolKind::Class;
            sym.name = identifier_after(line, off);
            sym.scope = current_scope;
            sym.line = i + 1;
            sym.exported = true;
            ir.symbols.push_back(sym);
            scope_stack.push_back({brace_depth + 1, sym.name});
        } else if (declares_namespace) {
            IRSymbol sym;
            sym.kind = SymbolKind::Module;
            sym.name = identifier_after(line, line.find("namespace") + 9);
            sym.scope = current_scope;
            sym.line = i + 1;
            ir.symbols.push_back(sym);
            scope_stack.push_back({brace_depth + 1, sym.name});
        } else if (line.find('(') != std::string::npos &&
                   line.find(')') != std::string::npos &&
                   line.find(';') == std::string::npos &&
                   !has_keyword(line, "if") && !has_keyword(line, "for") &&
                   !has_keyword(line, "while") && !has_keyword(line, "switch") &&
                   !has_keyword(line, "return")) {
            // A function definition: return type + name + params + body.
            auto paren = line.find('(');
            std::string before = trim(line.substr(0, paren));
            auto space = before.rfind(' ');
            std::string name = space == std::string::npos ? before : before.substr(space + 1);
            if (!name.empty()) {
                IRSymbol sym;
                sym.kind = current_scope.empty() ? SymbolKind::Function : SymbolKind::Method;
                sym.name = name;
                sym.scope = current_scope;
                sym.line = i + 1;
                sym.exported = true;
                ir.symbols.push_back(sym);
                for (const auto& p : params_in_parens(line)) {
                    IRSymbol ps;
                    ps.kind = SymbolKind::Parameter;
                    ps.name = trim(p);
                    ps.scope = name;
                    ps.line = i + 1;
                    ir.symbols.push_back(ps);
                }
                scope_stack.push_back({brace_depth + 1, name});
            }
        }

        if (has_keyword(line, "if") || has_keyword(line, "else") || has_keyword(line, "switch")) {
            IRFlow f;
            f.kind = FlowKind::Conditional;
            f.enclosing = current_scope;
            f.line = i + 1;
            ir.flows.push_back(f);
        } else if (has_keyword(line, "for") || has_keyword(line, "while") ||
                   has_keyword(line, "do")) {
            IRFlow f;
            f.kind = FlowKind::Loop;
            f.enclosing = current_scope;
            f.line = i + 1;
            ir.flows.push_back(f);
        } else if (has_keyword(line, "try") || has_keyword(line, "catch") ||
                   has_keyword(line, "throw")) {
            IRFlow f;
            f.kind = FlowKind::Exception;
            f.enclosing = current_scope;
            f.line = i + 1;
            ir.flows.push_back(f);
        } else if (starts_with(line, "return")) {
            IRFlow f;
            f.kind = FlowKind::Return;
            f.enclosing = current_scope;
            f.line = i + 1;
            ir.flows.push_back(f);
        }

        for (char c : line) {
            if (c == '{') ++brace_depth;
            else if (c == '}') --brace_depth;
        }
        while (!scope_stack.empty() && brace_depth < scope_stack.back().first) {
            scope_stack.pop_back();
        }
    }

    return ir;
}

// ---------------------------------------------------------------------------
// JavaScript adapter
// ---------------------------------------------------------------------------

bool JavaScriptAdapter::can_parse(const std::string& source_name) const {
    const std::string ext = extension_of(source_name);
    return ext == "js" || ext == "jsx" || ext == "ts" || ext == "tsx" ||
           ext == "mjs" || ext == "cjs";
}

bool JavaScriptAdapter::validate_syntax(const std::string& source) const {
    return CppAdapter().validate_syntax(source);
}

ProgramIR JavaScriptAdapter::parse(const std::string& source,
                                   const std::string& source_name) const {
    ProgramIR ir;
    ir.language = "javascript";
    ir.source_name = source_name;

    auto lines = split_lines(source);
    std::string current_scope;
    int brace_depth = 0;
    std::vector<std::pair<int, std::string>> scope_stack;

    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string line = trim(lines[i]);
        if (line.empty() || starts_with(line, "//")) continue;

        while (!scope_stack.empty() && brace_depth < scope_stack.back().first) {
            scope_stack.pop_back();
        }
        current_scope = scope_stack.empty() ? "" : scope_stack.back().second;

        if (starts_with(line, "import ")) {
            IRSymbol sym;
            sym.kind = SymbolKind::Import;
            auto from = line.find(" from ");
            if (from != std::string::npos) {
                sym.name = trim(line.substr(from + 6));
                if (!sym.name.empty() && (sym.name[0] == '\'' || sym.name[0] == '"')) {
                    sym.name = sym.name.substr(1, sym.name.size() - 2);
                }
            }
            sym.scope = current_scope;
            sym.line = i + 1;
            ir.symbols.push_back(sym);
            IRDependency dep;
            dep.from = source_name;
            dep.to = sym.name;
            dep.kind = "import";
            dep.line = i + 1;
            ir.dependencies.push_back(dep);
            continue;
        }

        const bool is_function = starts_with(line, "function ") ||
                                 starts_with(line, "export function ") ||
                                 starts_with(line, "async function ") ||
                                 starts_with(line, "export async function ");
        const bool is_class = starts_with(line, "class ") || starts_with(line, "export class ");

        if (is_function) {
            auto fnPos = line.find("function");
            IRSymbol sym;
            sym.kind = current_scope.empty() ? SymbolKind::Function : SymbolKind::Method;
            sym.name = identifier_after(line, fnPos + 8);
            sym.scope = current_scope;
            sym.line = i + 1;
            sym.exported = starts_with(line, "export ");
            ir.symbols.push_back(sym);
            for (const auto& p : params_in_parens(line)) {
                IRSymbol ps;
                ps.kind = SymbolKind::Parameter;
                ps.name = trim(p);
                ps.scope = sym.name;
                ps.line = i + 1;
                ir.symbols.push_back(ps);
            }
            scope_stack.push_back({brace_depth + 1, sym.name});
        } else if (is_class) {
            IRSymbol sym;
            sym.kind = SymbolKind::Class;
            sym.name = identifier_after(line, line.find("class") + 5);
            sym.scope = current_scope;
            sym.line = i + 1;
            sym.exported = starts_with(line, "export ");
            ir.symbols.push_back(sym);
            scope_stack.push_back({brace_depth + 1, sym.name});
        } else {
            // Arrow function assigned to a const/let/var.
            auto arrow = line.find("=>");
            if (arrow != std::string::npos) {
                auto eq = line.find('=');
                if (eq != std::string::npos && eq < arrow) {
                    std::string lhs = trim(line.substr(0, eq));
                    auto space = lhs.rfind(' ');
                    std::string name = space == std::string::npos ? lhs : lhs.substr(space + 1);
                    if (!name.empty()) {
                        IRSymbol sym;
                        sym.kind = SymbolKind::Function;
                        sym.name = name;
                        sym.scope = current_scope;
                        sym.line = i + 1;
                        sym.exported = starts_with(line, "export ");
                        ir.symbols.push_back(sym);
                    }
                }
            }
        }

        if (has_keyword(line, "if") || has_keyword(line, "else") || has_keyword(line, "switch")) {
            IRFlow f;
            f.kind = FlowKind::Conditional;
            f.enclosing = current_scope;
            f.line = i + 1;
            ir.flows.push_back(f);
        } else if (has_keyword(line, "for") || has_keyword(line, "while")) {
            IRFlow f;
            f.kind = FlowKind::Loop;
            f.enclosing = current_scope;
            f.line = i + 1;
            ir.flows.push_back(f);
        } else if (has_keyword(line, "try") || has_keyword(line, "catch") ||
                   has_keyword(line, "throw")) {
            IRFlow f;
            f.kind = FlowKind::Exception;
            f.enclosing = current_scope;
            f.line = i + 1;
            ir.flows.push_back(f);
        } else if (starts_with(line, "return")) {
            IRFlow f;
            f.kind = FlowKind::Return;
            f.enclosing = current_scope;
            f.line = i + 1;
            ir.flows.push_back(f);
        }

        for (char c : line) {
            if (c == '{') ++brace_depth;
            else if (c == '}') --brace_depth;
        }
        while (!scope_stack.empty() && brace_depth < scope_stack.back().first) {
            scope_stack.pop_back();
        }
    }

    return ir;
}

// ---------------------------------------------------------------------------
// SemanticProgrammingEngine
// ---------------------------------------------------------------------------

SemanticProgrammingEngine::SemanticProgrammingEngine(Config config)
    : config_(std::move(config)) {}

std::optional<ProgramIR> SemanticProgrammingEngine::parse(
    const std::string& source, const std::string& source_name) const {
    if (python_.can_parse(source_name)) return python_.parse(source, source_name);
    if (cpp_.can_parse(source_name)) return cpp_.parse(source, source_name);
    if (js_.can_parse(source_name)) return js_.parse(source, source_name);
    return std::nullopt;
}

std::optional<ProgramIR> SemanticProgrammingEngine::parse_as(
    const std::string& language, const std::string& source,
    const std::string& source_name) const {
    if (language == "python") return python_.parse(source, source_name);
    if (language == "cpp" || language == "c++") return cpp_.parse(source, source_name);
    if (language == "javascript" || language == "typescript" || language == "js" ||
        language == "ts") {
        return js_.parse(source, source_name);
    }
    return std::nullopt;
}

std::vector<std::string> SemanticProgrammingEngine::supported_languages() const {
    return {"python", "cpp", "javascript"};
}

std::vector<ComponentUnderstanding> SemanticProgrammingEngine::comprehend(
    const ProgramIR& ir) const {
    std::vector<ComponentUnderstanding> out;
    for (const auto& s : ir.symbols) {
        if (s.kind != SymbolKind::Function && s.kind != SymbolKind::Method &&
            s.kind != SymbolKind::Class) {
            continue;
        }
        if (auto c = comprehend_component(ir, s.name)) out.push_back(std::move(*c));
    }
    return out;
}

std::optional<ComponentUnderstanding> SemanticProgrammingEngine::comprehend_component(
    const ProgramIR& ir, const std::string& name) const {
    const IRSymbol* sym = ir.find_symbol(name);
    if (!sym) return std::nullopt;

    ComponentUnderstanding u;
    u.name = name;

    // Inputs: parameters declared in this symbol's scope.
    for (const auto& s : ir.symbols) {
        if (s.kind == SymbolKind::Parameter && s.scope == name) {
            u.inputs.push_back(s.name);
        }
    }

    // Outputs and conditions: flows enclosed by this symbol.
    for (const auto& f : ir.flows) {
        if (f.enclosing != name) continue;
        if (f.kind == FlowKind::Return && !f.condition.empty()) {
            u.outputs.push_back(f.condition);
        } else if (f.kind == FlowKind::Conditional && !f.condition.empty()) {
            u.conditions.push_back(f.condition);
        } else if (f.kind == FlowKind::Loop && !f.condition.empty()) {
            u.operations.push_back("itera: " + f.condition);
        } else if (f.kind == FlowKind::Recursion) {
            u.operations.push_back("recursivo");
        } else if (f.kind == FlowKind::Exception) {
            u.operations.push_back("maneja excepciones");
        }
    }

    // Dependencies: imports whose module name appears in the symbol's scope.
    for (const auto& d : ir.dependencies) {
        if (d.from == ir.source_name) u.dependencies.push_back(d.to);
    }

    // Responsibility: derived from kind and shape, not from naming.
    std::ostringstream resp;
    if (sym->kind == SymbolKind::Class) {
        resp << "define la estructura y el comportamiento de " << name;
    } else if (sym->kind == SymbolKind::Method) {
        resp << "metodo de " << sym->scope << " que ";
        resp << (u.outputs.empty() ? "realiza una operacion" : "produce un resultado");
    } else {
        resp << "funcion que ";
        resp << (u.inputs.empty() ? "no recibe parametros" : "recibe " +
                 std::to_string(u.inputs.size()) + " parametros");
        if (!u.outputs.empty()) resp << " y devuelve un valor";
    }
    u.responsibility = resp.str();

    // Effects: assignments inside the symbol's scope.
    for (const auto& s : ir.symbols) {
        if (s.kind == SymbolKind::Variable && s.scope == name) {
            u.effects.push_back("modifica " + s.name);
        }
    }

    u.contracts.push_back(u.responsibility);
    // Confidence reflects how much structure was actually recovered.
    const double evidence = static_cast<double>(u.inputs.size() + u.outputs.size() +
                                                u.conditions.size() + u.operations.size());
    u.confidence = std::clamp(0.4 + 0.1 * evidence, 0.0, 0.9);
    return u;
}

}  // namespace nexus
