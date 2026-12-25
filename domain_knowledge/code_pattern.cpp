#include "domain_knowledge/code_pattern.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace nexus::domain {
namespace {

bool starts_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

bool contains(const std::string& s, const std::string& p) {
    return s.find(p) != std::string::npos;
}

std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> split_lines(const std::string& src) {
    std::vector<std::string> out;
    std::istringstream is(src);
    std::string line;
    while (std::getline(is, line)) out.push_back(line);
    return out;
}

// Extrae el nombre de identificador tras una palabra clave.
std::string ident_after(const std::string& line, const std::string& kw) {
    auto pos = line.find(kw);
    if (pos == std::string::npos) return {};
    pos += kw.size();
    while (pos < line.size() && std::isspace(static_cast<unsigned char>(line[pos])))
        ++pos;
    std::string id;
    while (pos < line.size()) {
        char c = line[pos];
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') {
            id.push_back(c);
            ++pos;
        } else {
            break;
        }
    }
    return id;
}

CodePattern make(const std::string& id, const std::string& language,
                 const std::string& construct, const std::string& skeleton,
                 std::vector<std::string> slots,
                 std::vector<Competence> comps, const std::string& origin,
                 std::size_t line) {
    CodePattern p;
    p.id = id;
    p.language = language;
    p.construct = construct;
    p.skeleton = skeleton;
    p.slots = std::move(slots);
    p.competences = std::move(comps);
    p.examples.push_back(origin + ":" + std::to_string(line));
    p.frequency = 1;
    p.quality = 0.5;
    return p;
}

}  // namespace

std::vector<CodePattern> PatternExtractor::from_source(
    const std::string& language, const std::string& source,
    const std::string& origin) const {
    std::vector<CodePattern> out;
    const auto lines = split_lines(source);

    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string& raw = lines[i];
        const std::string t = trim(raw);
        if (t.empty()) continue;
        const std::size_t ln = i + 1;

        // --- TSX / TS / JS ---
        if (language == "tsx" || language == "ts" || language == "js" ||
            language == "jsx") {
            // Componente React cliente
            if (starts_with(t, "'use client'") || starts_with(t, "\"use client\"")) {
                out.push_back(make("react_client_component", language, "component",
                                   "'use client';\nexport function ${NAME}(${PROPS}) {\n  return (${JSX});\n}",
                                   {"NAME", "PROPS", "JSX"},
                                   {Competence::Abstract, Competence::Declare},
                                   origin, ln));
                continue;
            }
            // Hook personalizado (antes que 'export function', porque un hook
            // también empieza así y debe clasificarse como hook, no componente).
            if (starts_with(t, "export function use") || starts_with(t, "function use")) {
                out.push_back(make("react_hook", language, "hook",
                                   "export function ${NAME}(${ARGS}) {\n  const [${STATE}, ${SET}] = useState(${INIT});\n  return { ${STATE} };\n}",
                                   {"NAME", "ARGS", "STATE", "SET", "INIT"},
                                   {Competence::Abstract, Competence::Control},
                                   origin, ln));
                continue;
            }
            // Componente servidor / función exportada que devuelve JSX
            if (starts_with(t, "export default function") ||
                starts_with(t, "export function")) {
                const std::string name = ident_after(t, "function");
                if (!name.empty()) {
                    out.push_back(make("react_server_component", language, "component",
                                       "export default function ${NAME}(${PROPS}) {\n  return (${JSX});\n}",
                                       {"NAME", "PROPS", "JSX"},
                                       {Competence::Abstract, Competence::Declare},
                                       origin, ln));
                    continue;
                }
            }
            // Handler de evento API (Next App Router)
            if (starts_with(t, "export async function GET") ||
                starts_with(t, "export async function POST") ||
                starts_with(t, "export async function PUT") ||
                starts_with(t, "export async function DELETE")) {
                out.push_back(make("next_route_handler", language, "api",
                                   "export async function ${METHOD}(req: Request) {\n  const body = await req.json();\n  return Response.json({ ${RESULT} });\n}",
                                   {"METHOD", "RESULT"},
                                   {Competence::Communicate, Competence::Secure},
                                   origin, ln));
                continue;
            }
            // Llamada fetch
            if (contains(t, "await fetch(")) {
                out.push_back(make("fetch_call", language, "io",
                                   "const res = await fetch(`${URL}`, { method: '${METHOD}' });\nconst data = await res.json();",
                                   {"URL", "METHOD"},
                                   {Competence::Communicate},
                                   origin, ln));
                continue;
            }
            // Validación zod
            if (contains(t, "z.object(")) {
                out.push_back(make("zod_schema", language, "validation",
                                   "const ${NAME} = z.object({ ${FIELDS} });",
                                   {"NAME", "FIELDS"},
                                   {Competence::Verify, Competence::Declare},
                                   origin, ln));
                continue;
            }
            // Estado zustand
            if (contains(t, "create(") && contains(t, "set)") ) {
                out.push_back(make("zustand_store", language, "state",
                                   "export const use${NAME} = create((set) => ({ ${FIELDS} }));",
                                   {"NAME", "FIELDS"},
                                   {Competence::Abstract, Competence::Organize},
                                   origin, ln));
                continue;
            }
            // Interfaz / tipo
            if (starts_with(t, "export interface") || starts_with(t, "interface")) {
                out.push_back(make("ts_interface", language, "type",
                                   "export interface ${NAME} {\n  ${FIELDS}\n}",
                                   {"NAME", "FIELDS"},
                                   {Competence::Declare, Competence::Abstract},
                                   origin, ln));
                continue;
            }
            if (starts_with(t, "export type") || starts_with(t, "type ")) {
                out.push_back(make("ts_type_alias", language, "type",
                                   "export type ${NAME} = ${SHAPE};",
                                   {"NAME", "SHAPE"},
                                   {Competence::Declare},
                                   origin, ln));
                continue;
            }
            // Import de módulo
            if (starts_with(t, "import ")) {
                out.push_back(make("es_import", language, "module",
                                   "import { ${NAMES} } from '${MODULE}';",
                                   {"NAMES", "MODULE"},
                                   {Competence::Organize},
                                   origin, ln));
                continue;
            }
            // Bucle
            if (starts_with(t, "for (") || starts_with(t, "for(")) {
                out.push_back(make("js_for_loop", language, "loop",
                                   "for (const ${ITEM} of ${COLLECTION}) {\n  ${BODY}\n}",
                                   {"ITEM", "COLLECTION", "BODY"},
                                   {Competence::Control},
                                   origin, ln));
                continue;
            }
            // Condicional
            if (starts_with(t, "if (") || starts_with(t, "if(")) {
                out.push_back(make("js_if", language, "control",
                                   "if (${COND}) {\n  ${BODY}\n}",
                                   {"COND", "BODY"},
                                   {Competence::Control},
                                   origin, ln));
                continue;
            }
            // try/catch
            if (starts_with(t, "try {")) {
                out.push_back(make("js_try_catch", language, "error",
                                   "try {\n  ${BODY}\n} catch (err) {\n  ${HANDLE}\n}",
                                   {"BODY", "HANDLE"},
                                   {Competence::Verify, Competence::Control},
                                   origin, ln));
                continue;
            }
        }

        // --- C++ ---
        if (language == "cpp" || language == "hpp" || language == "cc" ||
            language == "h") {
            if (starts_with(t, "class ") || starts_with(t, "struct ")) {
                out.push_back(make("cpp_class", language, "class",
                                   "class ${NAME} {\n public:\n  ${METHODS}\n private:\n  ${FIELDS}\n};",
                                   {"NAME", "METHODS", "FIELDS"},
                                   {Competence::Abstract, Competence::Declare},
                                   origin, ln));
                continue;
            }
            if (starts_with(t, "namespace ")) {
                out.push_back(make("cpp_namespace", language, "module",
                                   "namespace ${NAME} {\n  ${BODY}\n}",
                                   {"NAME", "BODY"},
                                   {Competence::Organize},
                                   origin, ln));
                continue;
            }
            if (contains(t, "std::unique_ptr<") || contains(t, "std::shared_ptr<")) {
                out.push_back(make("cpp_smart_pointer", language, "memory",
                                   "auto ${NAME} = std::make_unique<${TYPE}>(${ARGS});",
                                   {"NAME", "TYPE", "ARGS"},
                                   {Competence::Declare},
                                   origin, ln));
                continue;
            }
            if (contains(t, "std::vector<")) {
                out.push_back(make("cpp_vector", language, "container",
                                   "std::vector<${TYPE}> ${NAME};",
                                   {"TYPE", "NAME"},
                                   {Competence::Declare},
                                   origin, ln));
                continue;
            }
            if (starts_with(t, "template <") || starts_with(t, "template<")) {
                out.push_back(make("cpp_template", language, "generic",
                                   "template <typename ${T}>\n${RET} ${NAME}(${ARGS});",
                                   {"T", "RET", "NAME", "ARGS"},
                                   {Competence::Abstract},
                                   origin, ln));
                continue;
            }
            if (contains(t, "for (") && contains(t, ": ")) {
                out.push_back(make("cpp_range_for", language, "loop",
                                   "for (const auto& ${ITEM} : ${COLLECTION}) {\n  ${BODY}\n}",
                                   {"ITEM", "COLLECTION", "BODY"},
                                   {Competence::Control},
                                   origin, ln));
                continue;
            }
        }

        // --- Python ---
        if (language == "py") {
            if (starts_with(t, "def ")) {
                out.push_back(make("py_function", language, "function",
                                   "def ${NAME}(${ARGS}):\n    ${BODY}",
                                   {"NAME", "ARGS", "BODY"},
                                   {Competence::Abstract},
                                   origin, ln));
                continue;
            }
            if (starts_with(t, "class ")) {
                out.push_back(make("py_class", language, "class",
                                   "class ${NAME}:\n    def __init__(self, ${ARGS}):\n        ${BODY}",
                                   {"NAME", "ARGS", "BODY"},
                                   {Competence::Abstract, Competence::Declare},
                                   origin, ln));
                continue;
            }
            if (starts_with(t, "async def ")) {
                out.push_back(make("py_async_function", language, "function",
                                   "async def ${NAME}(${ARGS}):\n    ${BODY}",
                                   {"NAME", "ARGS", "BODY"},
                                   {Competence::Concurrent, Competence::Abstract},
                                   origin, ln));
                continue;
            }
            if (starts_with(t, "@")) {
                out.push_back(make("py_decorator", language, "decorator",
                                   "@${DECORATOR}\ndef ${NAME}(${ARGS}):\n    ${BODY}",
                                   {"DECORATOR", "NAME", "ARGS", "BODY"},
                                   {Competence::Abstract},
                                   origin, ln));
                continue;
            }
        }
    }

    return out;
}

std::string PatternExtractor::signature(const CodePattern& p) {
    return p.language + "|" + p.construct + "|" + p.id;
}

void PatternExtractor::merge(CodePattern& into, const CodePattern& other) {
    if (signature(into) != signature(other)) return;
    into.frequency += other.frequency;
    for (const auto& ex : other.examples) {
        if (into.examples.size() < 32) into.examples.push_back(ex);
    }
    if (other.quality > into.quality) into.quality = other.quality;
}

}  // namespace nexus::domain
