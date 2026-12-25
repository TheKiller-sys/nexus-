#include "domain_knowledge/problem_solver.hpp"

#include "reasoning_engine/conceptual_retrieval.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <regex>
#include <sstream>

namespace nexus::domain {

using namespace nexus::abstract;

const char* to_string(ProblemShape s) noexcept {
    switch (s) {
        case ProblemShape::Unknown: return "unknown";
        case ProblemShape::CountRange: return "count_range";
        case ProblemShape::ConditionalOutput: return "conditional_output";
        case ProblemShape::FunctionDef: return "function_def";
        case ProblemShape::ReadAndBranch: return "read_and_branch";
        case ProblemShape::Accumulate: return "accumulate";
        case ProblemShape::SearchInList: return "search_in_list";
        case ProblemShape::MapList: return "map_list";
        case ProblemShape::FilterList: return "filter_list";
    }
    return "unknown";
}

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool has(const std::string& hay, const std::string& needle) {
    return hay.find(needle) != std::string::npos;
}

// Extrae todos los enteros de la intención, en orden de aparición.
std::vector<long long> extract_numbers(const std::string& s) {
    std::vector<long long> out;
    std::regex re(R"(-?\d+)");
    for (auto it = std::sregex_iterator(s.begin(), s.end(), re);
         it != std::sregex_iterator(); ++it) {
        try {
            out.push_back(std::stoll(it->str()));
        } catch (...) {
            // número fuera de rango: se ignora
        }
    }
    return out;
}

// Palabras que no son identificadores válidos en una intención.
bool is_stopword(const std::string& w) {
    static const char* kStop[] = {
        "de", "del", "la", "el", "los", "las", "un", "una", "que", "en",
        "y", "o", "para", "por", "con", "sin", "al", "a", "si", "no",
        "es", "son", "sea", "imprime", "imprimir", "muestra", "mostrar",
        "script", "programa", "codigo", "funcion", "hazme", "crea", "dame",
        "javascript", "python", "typescript", "cpp", "rust", "js", "py",
        "cada", "todo", "todos", "elemento", "elementos", "numero", "numeros",
        "lista", "mayores", "menores", "entrada", "lee", "leer", "di", "decir",
        "del", "desde", "hasta", "hasta", "cuenta", "contar", "cuente",
    };
    for (const char* s : kStop) {
        if (w == s) return true;
    }
    return false;
}

std::vector<std::string> extract_identifiers(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (std::isalpha(static_cast<unsigned char>(c))) {
            cur.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        } else {
            if (!cur.empty() && !is_stopword(cur) && cur.size() > 1) {
                if (std::find(out.begin(), out.end(), cur) == out.end()) {
                    out.push_back(cur);
                }
            }
            cur.clear();
        }
    }
    if (!cur.empty() && !is_stopword(cur) && cur.size() > 1) {
        if (std::find(out.begin(), out.end(), cur) == out.end()) {
            out.push_back(cur);
        }
    }
    return out;
}

std::string detect_language_hint(const std::string& low) {
    if (has(low, "javascript") || has(low, " js")) return "javascript";
    if (has(low, "typescript") || has(low, " ts")) return "typescript";
    if (has(low, "python") || has(low, " py")) return "python";
    if (has(low, "c++") || has(low, "cpp")) return "cpp";
    if (has(low, "rust")) return "rust";
    return "";
}

// Detecta el texto de salida: entre comillas, o tras "imprime"/"imprimir".
std::string extract_output_text(const std::string& s) {
    // Primero: texto entre comillas dobles o simples.
    std::regex quoted(R"RX("([^"]*)"|'([^']*)')RX");
    std::smatch m;
    if (std::regex_search(s, m, quoted)) {
        return m[1].matched ? m[1].str() : m[2].str();
    }
    // Segundo: lo que sigue a "imprime"/"imprimir"/"muestra".
    static const char* kVerbs[] = {"imprime ", "imprimir ", "muestra ", "mostrar "};
    const std::string low = lower(s);
    for (const char* v : kVerbs) {
        const auto pos = low.find(v);
        if (pos != std::string::npos) {
            std::string tail = s.substr(pos + std::strlen(v));
            // Cortar en "si", "cuando", "en" (lenguaje)
            const std::string tail_low = lower(tail);
            for (const char* cut : {" si ", " cuando ", " en javascript", " en python",
                                    " en js", " en py", " en c++", " en cpp"}) {
                const auto p = tail_low.find(cut);
                if (p != std::string::npos) tail = tail.substr(0, p);
            }
            // Trim
            while (!tail.empty() && std::isspace(static_cast<unsigned char>(tail.back()))) {
                tail.pop_back();
            }
            if (!tail.empty()) return tail;
        }
    }
    return "";
}

// Detecta operador de comparación y el valor comparado.
std::pair<std::string, std::string> extract_condition(const std::string& s) {
    static const char* kOps[] = {">=", "<=", "==", "!=", ">", "<"};
    for (const char* op : kOps) {
        const auto pos = s.find(op);
        if (pos != std::string::npos) {
            std::string rhs;
            for (std::size_t i = pos + std::strlen(op); i < s.size(); ++i) {
                const char c = s[i];
                if (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-') {
                    rhs.push_back(c);
                } else if (!rhs.empty()) {
                    break;
                }
            }
            if (!rhs.empty()) return {op, rhs};
        }
    }
    return {"", ""};
}

// Nombre de función: "funcion que sume a y b" -> "sumar"; "una funcion llamada foo" -> "foo".
std::string extract_function_name(const std::string& s) {
    // Caso explícito: "funcion llamada NAME" / "funcion NAME"
    std::regex named(R"((?:funcion|function)\s+(?:llamada\s+|llamado\s+)?([a-zA-Z_][a-zA-Z0-9_]*))");
    std::smatch m;
    if (std::regex_search(s, m, named)) {
        const std::string cand = lower(m[1].str());
        if (cand != "que" && cand != "para" && cand != "de") return cand;
    }
    // Inferir del verbo: "que sume" -> "sumar", "que cuente" -> "contar"
    const std::string low = lower(s);
    if (has(low, "sume") || has(low, "suma") || has(low, "sumar")) return "sumar";
    if (has(low, "reste") || has(low, "resta") || has(low, "restar")) return "restar";
    if (has(low, "multiplique") || has(low, "multiplica")) return "multiplicar";
    if (has(low, "divida") || has(low, "divide")) return "dividir";
    if (has(low, "cuente") || has(low, "contar")) return "contar";
    if (has(low, "calcule") || has(low, "calcula")) return "calcular";
    return "operar";
}

// Parámetros: identificadores de una letra o nombres tras "que ... a y b".
std::vector<std::string> extract_params(const std::string& s) {
    std::vector<std::string> out;
    // Patrón "... a y b" / "... x, y"
    std::regex pair_re(R"(\b([a-zA-Z])\s+y\s+([a-zA-Z])\b)");
    std::smatch m;
    if (std::regex_search(s, m, pair_re)) {
        out.push_back(lower(m[1].str()));
        out.push_back(lower(m[2].str()));
        return out;
    }
    // Patrón "parametros a, b, c"
    const std::string low = lower(s);
    const auto pos = low.find("parametros ");
    if (pos != std::string::npos) {
        std::string tail = s.substr(pos + 11);
        std::string cur;
        for (char c : tail) {
            if (std::isalpha(static_cast<unsigned char>(c))) {
                cur.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            } else {
                if (!cur.empty() && cur.size() <= 3) out.push_back(cur);
                cur.clear();
            }
        }
        if (!cur.empty() && cur.size() <= 3) out.push_back(cur);
    }
    return out;
}

}  // namespace

IntentFacts extract_facts(const std::string& intent) {
    IntentFacts f;
    f.raw = intent;
    const std::string low = lower(intent);
    f.numbers = extract_numbers(intent);
    f.identifiers = extract_identifiers(intent);
    f.language_hint = detect_language_hint(low);
    auto [op, rhs] = extract_condition(intent);
    f.condition_op = op;
    f.compared_to = rhs;
    f.output_text = extract_output_text(intent);
    f.function_name = extract_function_name(intent);
    f.param_names = extract_params(intent);
    return f;
}

ProblemShape classify_intent(const std::string& intent) {
    const std::string low = lower(intent);

    // FunctionDef: "funcion que ..." / "una funcion que ..."
    if (has(low, "funcion que") || has(low, "funcion llamada") ||
        has(low, "function que") || has(low, "una funcion")) {
        return ProblemShape::FunctionDef;
    }

    // ReadAndBranch: "lee ... y di si ..." / "leer entrada"
    if ((has(low, "lee") || has(low, "leer") || has(low, "lea")) &&
        (has(low, "si") || has(low, "di ") || has(low, "decir") || has(low, "diga"))) {
        return ProblemShape::ReadAndBranch;
    }

    // Accumulate: "suma los numeros del X al Y" / "producto de"
    if ((has(low, "suma los") || has(low, "sumar los") || has(low, "suma de") ||
         has(low, "sumar de") || has(low, "acumula") || has(low, "total de")) &&
        !has(low, "funcion")) {
        return ProblemShape::Accumulate;
    }

    // SearchInList
    if (has(low, "busca") || has(low, "buscar") || has(low, "encuentra") ||
        has(low, "encontrar")) {
        return ProblemShape::SearchInList;
    }

    // MapList
    if ((has(low, "cada elemento") || has(low, "cada uno") || has(low, "mapea") ||
         has(low, "transforma")) &&
        (has(low, "multiplica") || has(low, "por 2") || has(low, "por 3") ||
         has(low, "por ") || has(low, "suma"))) {
        return ProblemShape::MapList;
    }

    // FilterList
    if (has(low, "filtra") || has(low, "filtrar") || has(low, "los mayores") ||
        has(low, "los menores") || has(low, "que sean mayores") ||
        has(low, "que sean menores")) {
        return ProblemShape::FilterList;
    }

    // CountRange: "cuenta/contar del X al Y" o "del X al Y"
    if ((has(low, "cuenta") || has(low, "contar") || has(low, "cuente") ||
         has(low, "imprime del") || has(low, "del ")) &&
        has(low, " al ")) {
        return ProblemShape::CountRange;
    }

    // ConditionalOutput: "si COND imprime X"
    if (has(low, "si ") && (has(low, "imprime") || has(low, "imprimir") ||
                            has(low, "muestra") || has(low, "mostrar"))) {
        return ProblemShape::ConditionalOutput;
    }

    return ProblemShape::Unknown;
}

namespace {

SolveResult finish(ProblemShape shape, AbstractProgram program) {
    SolveResult r;
    r.shape = shape;
    const auto rep = validate(program);
    if (!rep.ok) {
        r.ok = false;
        std::ostringstream os;
        os << "AST invalido:";
        for (const auto& i : rep.issues) os << " [" << i.path << "] " << i.message << ";";
        r.reason = os.str();
        return r;
    }
    r.ok = true;
    r.program = std::move(program);
    return r;
}

SolveResult fail(ProblemShape shape, const std::string& reason) {
    SolveResult r;
    r.shape = shape;
    r.ok = false;
    r.reason = reason;
    return r;
}

// --- Esqueletos de AST -----------------------------------------------------

SolveResult build_count_range(const IntentFacts& f) {
    if (f.numbers.size() < 2) {
        return fail(ProblemShape::CountRange,
                    "necesito dos numeros (inicio y fin) para contar un rango");
    }
    const long long from = f.numbers[0];
    const long long to = f.numbers[1];
    const std::string var = "i";

    AbstractProgram p;
    // for (let i = FROM; i <= TO; i = i + 1) { print(i); }
    auto init = make_let(var, make_int(from), "int");
    auto cond = make_binary(BinaryOp::Le, make_var(var), make_int(to));
    auto step = make_assign(var, make_binary(BinaryOp::Add, make_var(var), make_int(1)));
    std::vector<StmtPtr> body{make_print(make_var(var))};
    p.statements.push_back(make_for(init, cond, step, body));
    return finish(ProblemShape::CountRange, std::move(p));
}

SolveResult build_conditional_output(const IntentFacts& f) {
    // Necesitamos una condición y un texto de salida.
    std::string subject = "x";
    std::string op = f.condition_op;
    std::string rhs = f.compared_to;

    if (op.empty()) {
        // Sin operador explícito: intentar "si es positivo/negativo/par/impar"
        const std::string low = lower(f.raw);
        if (has(low, "positivo")) { op = ">"; rhs = "0"; }
        else if (has(low, "negativo")) { op = "<"; rhs = "0"; }
        else if (has(low, "par")) { op = "%"; rhs = "2"; }
        else if (has(low, "impar")) { op = "%"; rhs = "2"; }
        else {
            return fail(ProblemShape::ConditionalOutput,
                        "no encuentro una condicion explicita en la intencion");
        }
    }

    // Sujeto: primer identificador no numérico que no sea el texto de salida.
    if (!f.identifiers.empty()) subject = f.identifiers.front();

    std::string out = f.output_text;
    if (out.empty()) out = "positivo";

    BinaryOp bop = BinaryOp::Gt;
    if (op == ">") bop = BinaryOp::Gt;
    else if (op == "<") bop = BinaryOp::Lt;
    else if (op == ">=") bop = BinaryOp::Ge;
    else if (op == "<=") bop = BinaryOp::Le;
    else if (op == "==") bop = BinaryOp::Eq;
    else if (op == "!=") bop = BinaryOp::Ne;
    else if (op == "%") bop = BinaryOp::Eq;  // se construye abajo

    ExprPtr cond;
    if (op == "%") {
        // x % 2 == 0  (par)  o  x % 2 != 0  (impar)
        const bool is_impar = has(lower(f.raw), "impar");
        auto mod = make_binary(BinaryOp::Mod, make_var(subject), make_int(2));
        cond = make_binary(is_impar ? BinaryOp::Ne : BinaryOp::Eq, mod, make_int(0));
    } else {
        long long rv = 0;
        try { rv = std::stoll(rhs); } catch (...) { rv = 0; }
        cond = make_binary(bop, make_var(subject), make_int(rv));
    }

    AbstractProgram p;
    // Declaramos el sujeto para que el AST valide aunque venga de fuera.
    p.statements.push_back(make_let(subject, make_int(0), "int"));
    p.statements.push_back(
        make_if(cond, {make_print(make_string(out))},
                {make_print(make_string("no " + out))}));
    return finish(ProblemShape::ConditionalOutput, std::move(p));
}

SolveResult build_function_def(const IntentFacts& f) {
    std::string name = f.function_name;
    if (name.empty()) name = "operar";

    std::vector<Param> params;
    for (const auto& p : f.param_names) params.push_back(Param{p, "int"});
    if (params.empty()) {
        // Sin parámetros explícitos: dos por defecto para operaciones binarias.
        params.push_back(Param{"a", "int"});
        params.push_back(Param{"b", "int"});
    }

    // Cuerpo según el verbo detectado.
    const std::string low = lower(f.raw);
    ExprPtr body_expr;
    if (name == "sumar" || has(low, "sume") || has(low, "suma")) {
        body_expr = make_binary(BinaryOp::Add, make_var(params[0].name),
                                make_var(params.size() > 1 ? params[1].name : params[0].name));
    } else if (name == "restar" || has(low, "reste") || has(low, "resta")) {
        body_expr = make_binary(BinaryOp::Sub, make_var(params[0].name),
                                make_var(params.size() > 1 ? params[1].name : params[0].name));
    } else if (name == "multiplicar" || has(low, "multiplique")) {
        body_expr = make_binary(BinaryOp::Mul, make_var(params[0].name),
                                make_var(params.size() > 1 ? params[1].name : params[0].name));
    } else if (name == "dividir" || has(low, "divida")) {
        body_expr = make_binary(BinaryOp::Div, make_var(params[0].name),
                                make_var(params.size() > 1 ? params[1].name : params[0].name));
    } else if (name == "contar") {
        // Función que imprime números del 1 al parámetro.
        std::vector<StmtPtr> body;
        const std::string var = "i";
        auto init = make_let(var, make_int(1), "int");
        auto cond = make_binary(BinaryOp::Le, make_var(var), make_var(params[0].name));
        auto step = make_assign(var, make_binary(BinaryOp::Add, make_var(var), make_int(1)));
        body.push_back(make_for(init, cond, step, {make_print(make_var(var))}));
        AbstractProgram p;
        p.functions.push_back(Function{name, params, "", body});
        return finish(ProblemShape::FunctionDef, std::move(p));
    } else {
        // Genérica: devuelve la suma de los parámetros.
        body_expr = make_binary(BinaryOp::Add, make_var(params[0].name),
                                make_var(params.size() > 1 ? params[1].name : params[0].name));
    }

    AbstractProgram p;
    p.functions.push_back(Function{name, params, "int", {make_return(body_expr)}});
    return finish(ProblemShape::FunctionDef, std::move(p));
}

SolveResult build_read_and_branch(const IntentFacts& f) {
    const std::string low = lower(f.raw);
    const std::string var = "entrada";

    ExprPtr read_call = make_call("read");
    ExprPtr cond;
    std::string yes_text = "si";
    std::string no_text = "no";

    if (has(low, "par") && !has(low, "impar")) {
        cond = make_binary(BinaryOp::Eq,
                           make_binary(BinaryOp::Mod, make_var(var), make_int(2)),
                           make_int(0));
        yes_text = "par";
        no_text = "impar";
    } else if (has(low, "impar")) {
        cond = make_binary(BinaryOp::Ne,
                           make_binary(BinaryOp::Mod, make_var(var), make_int(2)),
                           make_int(0));
        yes_text = "impar";
        no_text = "par";
    } else if (has(low, "positivo")) {
        cond = make_binary(BinaryOp::Gt, make_var(var), make_int(0));
        yes_text = "positivo";
        no_text = "no positivo";
    } else if (has(low, "negativo")) {
        cond = make_binary(BinaryOp::Lt, make_var(var), make_int(0));
        yes_text = "negativo";
        no_text = "no negativo";
    } else if (!f.condition_op.empty()) {
        long long rv = 0;
        try { rv = std::stoll(f.compared_to); } catch (...) { rv = 0; }
        BinaryOp bop = BinaryOp::Gt;
        if (f.condition_op == "<") bop = BinaryOp::Lt;
        else if (f.condition_op == ">=") bop = BinaryOp::Ge;
        else if (f.condition_op == "<=") bop = BinaryOp::Le;
        else if (f.condition_op == "==") bop = BinaryOp::Eq;
        else if (f.condition_op == "!=") bop = BinaryOp::Ne;
        cond = make_binary(bop, make_var(var), make_int(rv));
    } else {
        return fail(ProblemShape::ReadAndBranch,
                    "no encuentro la condicion a evaluar tras leer la entrada");
    }

    if (!f.output_text.empty()) {
        yes_text = f.output_text;
    }

    AbstractProgram p;
    p.statements.push_back(make_let(var, read_call, "int"));
    p.statements.push_back(make_if(cond, {make_print(make_string(yes_text))},
                                   {make_print(make_string(no_text))}));
    return finish(ProblemShape::ReadAndBranch, std::move(p));
}

SolveResult build_accumulate(const IntentFacts& f) {
    if (f.numbers.size() < 2) {
        return fail(ProblemShape::Accumulate,
                    "necesito el rango (dos numeros) para acumular");
    }
    const long long from = f.numbers[0];
    const long long to = f.numbers[1];

    AbstractProgram p;
    // total = 0; for (i = FROM; i <= TO; i = i+1) { total = total + i; } print(total);
    p.statements.push_back(make_let("total", make_int(0), "int"));
    p.statements.push_back(make_let("i", make_int(from), "int"));
    auto cond = make_binary(BinaryOp::Le, make_var("i"), make_int(to));
    auto step = make_assign("i", make_binary(BinaryOp::Add, make_var("i"), make_int(1)));
    auto accum = make_assign("total",
                             make_binary(BinaryOp::Add, make_var("total"), make_var("i")));
    p.statements.push_back(make_for(nullptr, cond, step, {accum}));
    p.statements.push_back(make_print(make_var("total")));
    return finish(ProblemShape::Accumulate, std::move(p));
}

SolveResult build_search_in_list(const IntentFacts& f) {
    // items = [...]; target = X; found = false; for each: if item == target found = true
    const long long target = f.numbers.empty() ? 0 : f.numbers.front();

    AbstractProgram p;
    p.statements.push_back(make_let("items", make_call("list", {}), "list"));
    p.statements.push_back(make_let("target", make_int(target), "int"));
    p.statements.push_back(make_let("found", make_bool(false), "bool"));
    auto cond = make_binary(BinaryOp::Eq, make_var("item"), make_var("target"));
    auto set_found = make_assign("found", make_bool(true));
    p.statements.push_back(
        make_for(make_let("item", make_int(0), "int"),
                 make_binary(BinaryOp::Lt, make_var("item"),
                             make_call("length", {make_var("items")})),
                 make_assign("item", make_binary(BinaryOp::Add, make_var("item"), make_int(1))),
                 {make_if(cond, {set_found})}));
    p.statements.push_back(make_print(make_var("found")));
    return finish(ProblemShape::SearchInList, std::move(p));
}

SolveResult build_map_list(const IntentFacts& f) {
    const std::string low = lower(f.raw);
    // Factor: número tras "por" o el primer número encontrado.
    long long factor = 2;
    if (!f.numbers.empty()) factor = f.numbers.front();
    else if (has(low, "por 3")) factor = 3;
    else if (has(low, "por 10")) factor = 10;

    BinaryOp op = BinaryOp::Mul;
    if (has(low, "suma") || has(low, "sumar")) op = BinaryOp::Add;

    AbstractProgram p;
    p.statements.push_back(make_let("items", make_call("list", {}), "list"));
    p.statements.push_back(make_let("result", make_call("list", {}), "list"));
    auto transform = make_call("append", {make_var("result"),
                                          make_binary(op, make_var("item"), make_int(factor))});
    p.statements.push_back(
        make_for(make_let("item", make_int(0), "int"),
                 make_binary(BinaryOp::Lt, make_var("item"),
                             make_call("length", {make_var("items")})),
                 make_assign("item", make_binary(BinaryOp::Add, make_var("item"), make_int(1))),
                 {make_expr_stmt(transform)}));
    p.statements.push_back(make_print(make_var("result")));
    return finish(ProblemShape::MapList, std::move(p));
}

SolveResult build_filter_list(const IntentFacts& f) {
    const std::string low = lower(f.raw);
    long long threshold = f.numbers.empty() ? 5 : f.numbers.front();
    BinaryOp op = BinaryOp::Gt;
    if (has(low, "menores") || has(low, "menor que")) op = BinaryOp::Lt;

    AbstractProgram p;
    p.statements.push_back(make_let("items", make_call("list", {}), "list"));
    p.statements.push_back(make_let("result", make_call("list", {}), "list"));
    auto cond = make_binary(op, make_var("item"), make_int(threshold));
    auto push = make_expr_stmt(make_call("append", {make_var("result"), make_var("item")}));
    p.statements.push_back(
        make_for(make_let("item", make_int(0), "int"),
                 make_binary(BinaryOp::Lt, make_var("item"),
                             make_call("length", {make_var("items")})),
                 make_assign("item", make_binary(BinaryOp::Add, make_var("item"), make_int(1))),
                 {make_if(cond, {push})}));
    p.statements.push_back(make_print(make_var("result")));
    return finish(ProblemShape::FilterList, std::move(p));
}

}  // namespace

SolveResult solve_as(ProblemShape shape, const IntentFacts& facts) {
    switch (shape) {
        case ProblemShape::CountRange: return build_count_range(facts);
        case ProblemShape::ConditionalOutput: return build_conditional_output(facts);
        case ProblemShape::FunctionDef: return build_function_def(facts);
        case ProblemShape::ReadAndBranch: return build_read_and_branch(facts);
        case ProblemShape::Accumulate: return build_accumulate(facts);
        case ProblemShape::SearchInList: return build_search_in_list(facts);
        case ProblemShape::MapList: return build_map_list(facts);
        case ProblemShape::FilterList: return build_filter_list(facts);
        case ProblemShape::Unknown: break;
    }
    return fail(ProblemShape::Unknown,
                "no reconozco la intencion: no encaja en ningun shape conocido");
}

SolveResult solve_with_context(const std::string& intent,
                               const reasoning::ConceptualContext& ctx) {
    const auto facts = extract_facts(intent);
    const auto shape = classify_intent(intent);

    // Si el shape es desconocido, no inventamos uno: declaramos que el
    // catálogo no cubre el problema.
    if (shape == ProblemShape::Unknown) {
        return fail(ProblemShape::Unknown,
                    "no reconozco la intencion: no encaja en ningun shape conocido");
    }

    // Roles criticos ausentes: rechazar en vez de rellenar con defaults.
    // Los shapes puramente estructurales (contar un rango) no requieren
    // concepto alguno; los que operan sobre un sujeto o coleccion si.
    const bool needs_patient =
        shape == ProblemShape::ConditionalOutput || shape == ProblemShape::FunctionDef ||
        shape == ProblemShape::SearchInList || shape == ProblemShape::MapList ||
        shape == ProblemShape::FilterList;

    if (needs_patient && !ctx.role_bindings.count("patient")) {
        // Excepcion: si la intencion nombra explicitamente el sujeto
        // (ConditionalOutput con identificador propio, FunctionDef con
        // nombre de funcion), el contexto no es imprescindible porque el
        // propio texto de la intencion liga el rol. Solo se exige cuando
        // la intencion es generica y el sujeto tendria que inventarse.
        const bool intent_binds_subject =
            (shape == ProblemShape::ConditionalOutput && !facts.identifiers.empty()) ||
            (shape == ProblemShape::FunctionDef && !facts.function_name.empty());

        if (!intent_binds_subject) {
            SolveResult r = fail(shape, "falta el concepto sobre el que operar (patient)");
            r.reason += ": el grafo no resolvio el objeto de la intencion";
            return r;
        }
    }

    return solve_as(shape, facts);
}

SolveResult solve(const std::string& intent) {
    // Sin contexto explicito: se delega en la ruta con contexto para que el
    // guardián de roles se aplique de forma uniforme. Un shape que necesita
    // paciente y no lo tiene en la intencion falla aqui, no produce codigo
    // con sujetos inventados.
    return solve_with_context(intent, reasoning::ConceptualContext{});
}


}  // namespace nexus::domain
