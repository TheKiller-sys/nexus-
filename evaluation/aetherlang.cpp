#include "evaluation/aetherlang.hpp"

#include <cctype>
#include <functional>
#include <sstream>
#include <stdexcept>

namespace nexus::evaluation {
namespace {

struct Token {
    enum class Kind { Num, Ident, Op, LParen, RParen, LBrace, RBrace, End } kind;
    std::string text;
    long long num = 0;
};

std::vector<Token> tokenize_line(const std::string& line) {
    std::vector<Token> out;
    size_t i = 0;
    while (i < line.size()) {
        const char c = line[i];
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            long long v = 0;
            while (i < line.size() && std::isdigit(static_cast<unsigned char>(line[i]))) {
                v = v * 10 + (line[i] - '0');
                ++i;
            }
            Token t;
            t.kind = Token::Kind::Num;
            t.num = v;
            t.text = std::to_string(v);
            out.push_back(t);
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            std::string id;
            while (i < line.size() &&
                   (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_')) {
                id.push_back(line[i]);
                ++i;
            }
            Token t;
            t.kind = Token::Kind::Ident;
            t.text = id;
            out.push_back(t);
            continue;
        }
        if (c == '(') { out.push_back({Token::Kind::LParen, "("}); ++i; continue; }
        if (c == ')') { out.push_back({Token::Kind::RParen, ")"}); ++i; continue; }
        if (c == '{') { out.push_back({Token::Kind::LBrace, "{"}); ++i; continue; }
        if (c == '}') { out.push_back({Token::Kind::RBrace, "}"}); ++i; continue; }
        if (c == '=' && i + 1 < line.size() && line[i + 1] == '=') {
            out.push_back({Token::Kind::Op, "=="});
            i += 2;
            continue;
        }
        if (c == '+' || c == '-' || c == '*' || c == '/' || c == '<' || c == '>' || c == '=') {
            out.push_back({Token::Kind::Op, std::string(1, c)});
            ++i;
            continue;
        }
        // Unknown character: emit as op so the parser reports it.
        out.push_back({Token::Kind::Op, std::string(1, c)});
        ++i;
    }
    out.push_back({Token::Kind::End, ""});
    return out;
}

class ExprParser {
public:
    ExprParser(const std::vector<Token>& tokens, std::map<std::string, long long>& env)
        : t_(tokens), env_(env) {}

    long long parse() {
        const long long v = parse_or();
        if (pos_ < t_.size() && t_[pos_].kind != Token::Kind::End) {
            throw std::runtime_error("unexpected token '" + t_[pos_].text + "'");
        }
        return v;
    }

private:
    const std::vector<Token>& t_;
    std::map<std::string, long long>& env_;
    size_t pos_ = 0;

    const Token& peek() const { return t_[pos_]; }

    long long parse_or() {
        long long left = parse_and();
        while (peek().kind == Token::Kind::Ident && peek().text == "or") {
            ++pos_;
            const long long right = parse_and();
            left = (left != 0 || right != 0) ? 1 : 0;
        }
        return left;
    }

    long long parse_and() {
        long long left = parse_cmp();
        while (peek().kind == Token::Kind::Ident && peek().text == "and") {
            ++pos_;
            const long long right = parse_cmp();
            left = (left != 0 && right != 0) ? 1 : 0;
        }
        return left;
    }

    long long parse_cmp() {
        long long left = parse_add();
        while (peek().kind == Token::Kind::Op &&
               (peek().text == "==" || peek().text == "<" || peek().text == ">")) {
            const std::string op = peek().text;
            ++pos_;
            const long long right = parse_add();
            if (op == "==") left = (left == right) ? 1 : 0;
            else if (op == "<") left = (left < right) ? 1 : 0;
            else left = (left > right) ? 1 : 0;
        }
        return left;
    }

    long long parse_add() {
        long long left = parse_mul();
        while (peek().kind == Token::Kind::Op &&
               (peek().text == "+" || peek().text == "-")) {
            const std::string op = peek().text;
            ++pos_;
            const long long right = parse_mul();
            left = (op == "+") ? left + right : left - right;
        }
        return left;
    }

    long long parse_mul() {
        long long left = parse_unary();
        while (peek().kind == Token::Kind::Op &&
               (peek().text == "*" || peek().text == "/")) {
            const std::string op = peek().text;
            ++pos_;
            const long long right = parse_unary();
            if (op == "*") {
                left = left * right;
            } else {
                if (right == 0) throw std::runtime_error("division by zero");
                left = left / right;
            }
        }
        return left;
    }

    long long parse_unary() {
        if (peek().kind == Token::Kind::Ident && peek().text == "not") {
            ++pos_;
            return parse_unary() == 0 ? 1 : 0;
        }
        if (peek().kind == Token::Kind::Op && peek().text == "-") {
            ++pos_;
            return -parse_unary();
        }
        return parse_atom();
    }

    long long parse_atom() {
        if (peek().kind == Token::Kind::Num) {
            const long long v = peek().num;
            ++pos_;
            return v;
        }
        if (peek().kind == Token::Kind::LParen) {
            ++pos_;
            const long long v = parse_or();
            if (peek().kind != Token::Kind::RParen) {
                throw std::runtime_error("expected ')'");
            }
            ++pos_;
            return v;
        }
        if (peek().kind == Token::Kind::Ident) {
            const std::string name = peek().text;
            if (name == "true") { ++pos_; return 1; }
            if (name == "false") { ++pos_; return 0; }
            ++pos_;
            const auto it = env_.find(name);
            if (it == env_.end()) {
                throw std::runtime_error("undefined variable '" + name + "'");
            }
            return it->second;
        }
        throw std::runtime_error("expected expression");
    }
};

long long eval_expr(const std::string& text, std::map<std::string, long long>& env) {
    const auto tokens = tokenize_line(text);
    ExprParser p(tokens, env);
    return p.parse();
}

}  // namespace

InterpreterResult AetherLangInterpreter::run(const std::string& program) const {
    InterpreterResult result;

    std::vector<std::string> lines;
    {
        std::istringstream in(program);
        std::string line;
        while (std::getline(in, line)) {
            // strip comments
            const auto hash = line.find('#');
            if (hash != std::string::npos) line = line.substr(0, hash);
            // trim
            size_t b = line.find_first_not_of(" \t\r");
            if (b == std::string::npos) continue;
            size_t e = line.find_last_not_of(" \t\r");
            lines.push_back(line.substr(b, e - b + 1));
        }
    }

    std::map<std::string, long long> env;
    size_t pc = 0;
    size_t guard = 0;

    // Recursive block executor. Blocks are delimited by braces on their own
    // or on the same line as the header.
    std::function<void(size_t&, bool)> exec_block;

    exec_block = [&](size_t& idx, bool top) {
        while (idx < lines.size()) {
            const std::string line = lines[idx];
            if (line == "}") {
                if (top) throw std::runtime_error("unexpected '}'");
                ++idx;
                return;
            }
            // A bare '{' carries no instruction: it only opens a block whose
            // closing '}' is found by the caller. Synthetic wrappers insert
            // one so that a single statement can be executed as a block.
            if (line == "{") { ++idx; continue; }

            // A line may carry a block opener and its whole body on one line:
            //   if x > 3 { print 1 } else { print 0 }
            // We first split the line into a header and an optional inline body
            // so both layouts behave identically.
            const auto open = line.find('{');
            std::string head = line;
            std::string inline_body;
            bool opens = false;
            if (open != std::string::npos) {
                opens = true;
                head = line.substr(0, open);
                size_t e = head.find_last_not_of(" \t");
                head = (e == std::string::npos) ? std::string() : head.substr(0, e + 1);
                // The inline body ends at its OWN matching '}', found by brace
                // balancing: "if c { repeat 3 { x } }" must yield
                // "repeat 3 { x }", not "repeat 3 { x". A plain find('}') would
                // stop at the inner brace and leave the outer one dangling.
                int depth = 0;
                size_t close = std::string::npos;
                for (size_t k = open; k < line.size(); ++k) {
                    if (line[k] == '{') ++depth;
                    else if (line[k] == '}') {
                        --depth;
                        if (depth == 0) { close = k; break; }
                    }
                }
                if (close != std::string::npos) {
                    inline_body = line.substr(open + 1, close - open - 1);
                    size_t b = inline_body.find_first_not_of(" \t");
                    size_t eb = inline_body.find_last_not_of(" \t");
                    inline_body = (b == std::string::npos)
                                      ? std::string()
                                      : inline_body.substr(b, eb - b + 1);
                }

            }

            // Executes `inline_body` if present, otherwise the following lines
            // up to the matching '}'. Advances idx past the consumed lines.
            auto run_body = [&](bool execute) {
                if (!inline_body.empty()) {
                    // The inline body is a single statement, not a block. Wrap
                    // it in synthetic braces so exec_block finds its closing
                    // '}' instead of consuming the lines that follow.
                    if (execute) {
                        const auto saved_lines = lines;
                        lines.insert(lines.begin() + static_cast<long>(idx) + 1, "{");
                        lines.insert(lines.begin() + static_cast<long>(idx) + 2, inline_body);
                        lines.insert(lines.begin() + static_cast<long>(idx) + 3, "}");
                        size_t sub = idx + 1;
                        exec_block(sub, false);
                        lines = saved_lines;
                    }
                    ++idx;
                    return;
                }
                if (execute) {
                    exec_block(idx, false);
                } else {
                    std::map<std::string, long long> saved = env;
                    exec_block(idx, false);
                    env = saved;
                }
            };

            // Detects a trailing "else" clause on the same physical line.
            auto take_else = [&]() -> std::pair<bool, std::string> {
                if (inline_body.empty()) {
                    if (idx < lines.size()) {
                        const auto& nxt = lines[idx];
                        if (nxt.rfind("else", 0) == 0) {
                            const auto eopen = nxt.find('{');
                            if (eopen != std::string::npos) {
                                const auto eclose = nxt.rfind('}');
                                std::string body;
                                if (eclose != std::string::npos && eclose > eopen) {
                                    body = nxt.substr(eopen + 1, eclose - eopen - 1);
                                    size_t b = body.find_first_not_of(" \t");
                                    size_t eb = body.find_last_not_of(" \t");
                                    body = (b == std::string::npos)
                                               ? std::string()
                                               : body.substr(b, eb - b + 1);
                                }
                                ++idx;
                                return {true, body};
                            }
                            ++idx;
                            return {true, std::string()};
                        }
                    }
                    return {false, std::string()};
                }
                // Look for "} else {" inside the same line. The else keyword
                // sits *between* the closing brace of the then-branch and the
                // opening brace of the else-branch, so we must search from the
                // first '}' (not the last one, which is the final brace of the
                // whole line).
                const auto first_close = line.find('}');
                if (first_close == std::string::npos) return {false, std::string()};
                const auto else_pos = line.find("else", first_close);
                if (else_pos == std::string::npos) return {false, std::string()};
                const auto eopen = line.find('{', else_pos);
                std::string body;
                if (eopen != std::string::npos) {
                    const auto eclose = line.rfind('}');
                    if (eclose != std::string::npos && eclose > eopen) {
                        body = line.substr(eopen + 1, eclose - eopen - 1);
                        size_t b = body.find_first_not_of(" \t");
                        size_t eb = body.find_last_not_of(" \t");
                        body = (b == std::string::npos) ? std::string()
                                                        : body.substr(b, eb - b + 1);
                    }
                }
                return {true, body};
            };

            if (head.rfind("let ", 0) == 0) {
                const auto eq = head.find('=');
                if (eq == std::string::npos) throw std::runtime_error("let without '='");
                std::string name = head.substr(4, eq - 4);
                size_t b = name.find_first_not_of(" \t");
                size_t e = name.find_last_not_of(" \t");
                if (b == std::string::npos) throw std::runtime_error("let without name");
                name = name.substr(b, e - b + 1);
                env[name] = eval_expr(head.substr(eq + 1), env);
                ++idx;
                continue;
            }

            if (head.rfind("print ", 0) == 0) {
                result.output.push_back(std::to_string(eval_expr(head.substr(6), env)));
                ++idx;
                continue;
            }

            if (head.rfind("if ", 0) == 0) {
                if (!opens) throw std::runtime_error("if without block");
                const long long cond = eval_expr(head.substr(3), env);
                const auto else_info = take_else();
                const bool has_else = else_info.first;
                const std::string else_body = else_info.second;

                if (!inline_body.empty()) {
                    // Both branches live on this physical line. Execute exactly
                    // one of them and advance past the whole line once: the
                    // then-branch was already parsed into inline_body, the
                    // else-branch into else_body. Advancing twice would skip a
                    // following line; advancing zero times would re-run the
                    // header as a bare statement.
                    const std::string& chosen = (cond != 0) ? inline_body : else_body;
                    if (!chosen.empty()) {
                        const auto saved_lines = lines;
                        lines.insert(lines.begin() + static_cast<long>(idx) + 1, "{");
                        lines.insert(lines.begin() + static_cast<long>(idx) + 2, chosen);
                        lines.insert(lines.begin() + static_cast<long>(idx) + 3, "}");
                        size_t sub = idx + 1;
                        exec_block(sub, false);
                        lines = saved_lines;
                    }
                    ++idx;
                    continue;
                }

                run_body(cond != 0);
                if (has_else) {
                    const bool take_else_branch = (cond == 0);
                    if (!else_body.empty()) {
                        if (take_else_branch) {
                            const auto saved_lines = lines;
                            lines.insert(lines.begin() + static_cast<long>(idx), else_body);
                            size_t sub = idx;
                            exec_block(sub, false);
                            lines = saved_lines;
                        }
                    } else {
                        if (take_else_branch) {
                            exec_block(idx, false);
                        } else {
                            std::map<std::string, long long> saved = env;
                            exec_block(idx, false);
                            env = saved;
                        }
                    }
                }
                continue;
            }

            if (head.rfind("repeat ", 0) == 0) {

                if (!opens) throw std::runtime_error("repeat without block");
                const long long times = eval_expr(head.substr(7), env);
                if (times < 0) throw std::runtime_error("negative repeat count");
                if (!inline_body.empty()) {
                    // The inline body is a single statement, not a block. Wrap
                    // it in synthetic braces so exec_block finds its closing
                    // '}' instead of consuming the lines that follow.
                    const auto saved_lines = lines;
                    std::vector<std::string> wrapped;
                    wrapped.reserve(3);
                    wrapped.push_back("{");
                    wrapped.push_back(inline_body);
                    wrapped.push_back("}");
                    for (long long k = 0; k < times; ++k) {
                        lines.insert(lines.begin() + static_cast<long>(idx) + 1,
                                     wrapped.begin(), wrapped.end());
                        size_t sub = idx + 1;
                        exec_block(sub, false);
                        lines.erase(lines.begin() + static_cast<long>(idx) + 1,
                                    lines.begin() + static_cast<long>(idx) + 1 +
                                        static_cast<long>(wrapped.size()));
                    }
                    lines = saved_lines;
                    ++idx;
                } else {
                    ++idx;
                    const size_t body_start = idx;
                    for (long long k = 0; k < times; ++k) {
                        idx = body_start;
                        exec_block(idx, false);
                    }
                    if (times == 0) {
                        idx = body_start;
                        std::map<std::string, long long> saved = env;
                        exec_block(idx, false);
                        env = saved;
                    }
                }
                continue;
            }

            throw std::runtime_error("unknown instruction '" + head + "'");
        }
        if (!top) throw std::runtime_error("missing '}'");
    };

    try {
        exec_block(pc, true);
        result.ok = true;
        result.final_env = env;
    } catch (const std::exception& e) {
        result.ok = false;
        result.error = e.what();
    }
    (void)guard;
    return result;
}

std::string AetherLangInterpreter::rule_sheet() {
    return R"(AETHERLANG — REGLAS

Sintaxis (una instrucción por línea):
  let <nombre> = <expresion>
  print <expresion>
  if <condicion> { <bloque> } else { <bloque> }
  repeat <n> { <bloque> }

Expresiones:
  enteros: 0 1 2 ...
  variables: cualquier identificador declarado con let
  aritmetica: + - * /
  comparacion: == < >
  logica: and or not
  parentesis: ( )

Semantica:
  - Los valores son enteros. Verdadero es 1, falso es 0.
  - Una comparacion devuelve 1 o 0.
  - let asigna o reasigna en el entorno actual.
  - print emite el valor como linea de salida.
  - if ejecuta el bloque si la condicion es distinta de 0.
  - else es opcional.
  - repeat ejecuta el bloque exactamente n veces; n debe ser >= 0.
  - Las variables no declaradas son un error.
  - La division por cero es un error.

Restricciones:
  - No existen funciones ni recursion.
  - No existen cadenas ni listas.
  - El alcance es unico: no hay bloques anidados con variables locales.
)";
}

}  // namespace nexus::evaluation
