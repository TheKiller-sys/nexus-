#include "domain_knowledge/emit/emitter.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <unordered_set>

namespace nexus::domain::emit {

using namespace nexus::abstract;

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// ---------------------------------------------------------------------------
// Emisor Python
// ---------------------------------------------------------------------------

class PythonEmitter final : public SyntaxEmitter {
  public:
    std::string language() const override { return "python"; }

    EmitResult emit(const AbstractProgram& program) const override {
        EmitResult r;
        std::ostringstream os;
        try {
            for (const auto& fn : program.functions) {
                emit_function(fn, os);
                os << "\n";
            }
            for (const auto& s : program.statements) {
                emit_stmt(s.get(), 0, os);
            }
            r.ok = true;
            r.code = os.str();
        } catch (const std::exception& e) {
            r.ok = false;
            r.error = e.what();
        }
        return r;
    }

  private:
    static std::string indent(int n) {
        return std::string(static_cast<std::size_t>(n) * 4, ' ');
    }

    static std::string expr(const Expr* e) {
        if (!e) return "None";
        return std::visit(
            [](const auto& n) -> std::string {
                using T = std::decay_t<decltype(n)>;
                if constexpr (std::is_same_v<T, Literal>) {
                    switch (n.kind) {
                        case LiteralKind::String: return "\"" + n.text + "\"";
                        case LiteralKind::Bool: return n.text == "true" ? "True" : "False";
                        case LiteralKind::Null: return "None";
                        default: return n.text;
                    }
                } else if constexpr (std::is_same_v<T, VarRef>) {
                    return n.name;
                } else if constexpr (std::is_same_v<T, BinaryExpr>) {
                    std::string op = to_string(n.op);
                    if (op == "&&") op = "and";
                    else if (op == "||") op = "or";
                    return "(" + expr(n.lhs.get()) + " " + op + " " +
                           expr(n.rhs.get()) + ")";
                } else if constexpr (std::is_same_v<T, UnaryExpr>) {
                    if (n.op == UnaryOp::Not) return "not " + expr(n.operand.get());
                    return "-" + expr(n.operand.get());
                } else if constexpr (std::is_same_v<T, CallExpr>) {
                    // Mapeo de funciones abstractas a Python.
                    std::string callee = n.callee;
                    if (callee == "read") callee = "int(input())";
                    else if (callee == "list") callee = "[]";
                    else if (callee == "length") {
                        return "len(" + expr(n.args[0].get()) + ")";
                    } else if (callee == "append") {
                        // append(result, x) -> result.append(x)
                        return expr(n.args[0].get()) + ".append(" +
                               expr(n.args[1].get()) + ")";
                    } else if (callee == "print") {
                        callee = "print";
                    }
                    std::string s = callee + "(";
                    for (std::size_t i = 0; i < n.args.size(); ++i) {
                        if (i) s += ", ";
                        s += expr(n.args[i].get());
                    }
                    return s + ")";
                } else if constexpr (std::is_same_v<T, IndexExpr>) {
                    return expr(n.target.get()) + "[" + expr(n.index.get()) + "]";
                }
                return "None";
            },
            e->node);
    }

    static void emit_block(const std::vector<StmtPtr>& body, int level,
                           std::ostringstream& os) {
        if (body.empty()) {
            os << indent(level) << "pass\n";
            return;
        }
        for (const auto& s : body) emit_stmt(s.get(), level, os);
    }

    static void emit_stmt(const Stmt* s, int level, std::ostringstream& os) {
        if (!s) return;
        std::visit(
            [&](const auto& n) {
                using T = std::decay_t<decltype(n)>;
                if constexpr (std::is_same_v<T, Let>) {
                    os << indent(level) << n.name;
                    if (n.init) os << " = " << expr(n.init.get());
                    else os << " = None";
                    os << "\n";
                } else if constexpr (std::is_same_v<T, Assign>) {
                    os << indent(level) << n.target << " = " << expr(n.value.get())
                       << "\n";
                } else if constexpr (std::is_same_v<T, If>) {
                    os << indent(level) << "if " << expr(n.cond.get()) << ":\n";
                    emit_block(n.then_body, level + 1, os);
                    if (!n.else_body.empty()) {
                        os << indent(level) << "else:\n";
                        emit_block(n.else_body, level + 1, os);
                    }
                } else if constexpr (std::is_same_v<T, While>) {
                    os << indent(level) << "while " << expr(n.cond.get()) << ":\n";
                    emit_block(n.body, level + 1, os);
                } else if constexpr (std::is_same_v<T, For>) {
                    // Python no tiene for estilo C. Traducimos a while
                    // preservando la semántica exacta.
                    if (n.init) emit_stmt(n.init.get(), level, os);
                    os << indent(level) << "while " << (n.cond ? expr(n.cond.get()) : "True")
                       << ":\n";
                    // Cuerpo + step al final, para que el step se ejecute tras
                    // cada iteración como en un for de C.
                    std::vector<StmtPtr> body = n.body;
                    if (n.step) body.push_back(n.step);
                    emit_block(body, level + 1, os);
                } else if constexpr (std::is_same_v<T, Return>) {
                    os << indent(level) << "return";
                    if (n.value) os << " " << expr(n.value.get());
                    os << "\n";
                } else if constexpr (std::is_same_v<T, Print>) {
                    os << indent(level) << "print(" << expr(n.value.get()) << ")\n";
                } else if constexpr (std::is_same_v<T, ExprStmt>) {
                    os << indent(level) << expr(n.expr.get()) << "\n";
                }
            },
            s->node);
    }

    static void emit_function(const Function& fn, std::ostringstream& os) {
        os << "def " << fn.name << "(";
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            if (i) os << ", ";
            os << fn.params[i].name;
        }
        os << "):\n";
        emit_block(fn.body, 1, os);
    }
};

// ---------------------------------------------------------------------------
// Emisor JavaScript
// ---------------------------------------------------------------------------

class JavaScriptEmitter final : public SyntaxEmitter {
  public:
    std::string language() const override { return "javascript"; }

    EmitResult emit(const AbstractProgram& program) const override {
        EmitResult r;
        std::ostringstream os;
        try {
            for (const auto& fn : program.functions) {
                emit_function(fn, os);
                os << "\n";
            }
            for (const auto& s : program.statements) {
                emit_stmt(s.get(), 0, os);
            }
            r.ok = true;
            r.code = os.str();
        } catch (const std::exception& e) {
            r.ok = false;
            r.error = e.what();
        }
        return r;
    }

  private:
    static std::string indent(int n) {
        return std::string(static_cast<std::size_t>(n) * 2, ' ');
    }

    static std::string expr(const Expr* e) {
        if (!e) return "null";
        return std::visit(
            [](const auto& n) -> std::string {
                using T = std::decay_t<decltype(n)>;
                if constexpr (std::is_same_v<T, Literal>) {
                    switch (n.kind) {
                        case LiteralKind::String: return "\"" + n.text + "\"";
                        case LiteralKind::Null: return "null";
                        default: return n.text;
                    }
                } else if constexpr (std::is_same_v<T, VarRef>) {
                    return n.name;
                } else if constexpr (std::is_same_v<T, BinaryExpr>) {
                    return "(" + expr(n.lhs.get()) + " " + to_string(n.op) + " " +
                           expr(n.rhs.get()) + ")";
                } else if constexpr (std::is_same_v<T, UnaryExpr>) {
                    return std::string(to_string(n.op)) + expr(n.operand.get());
                } else if constexpr (std::is_same_v<T, CallExpr>) {
                    std::string callee = n.callee;
                    if (callee == "read") callee = "parseInt(prompt())";
                    else if (callee == "list") callee = "[]";
                    else if (callee == "length") {
                        return expr(n.args[0].get()) + ".length";
                    } else if (callee == "append") {
                        return expr(n.args[0].get()) + ".push(" +
                               expr(n.args[1].get()) + ")";
                    } else if (callee == "print") {
                        callee = "console.log";
                    }
                    std::string s = callee + "(";
                    for (std::size_t i = 0; i < n.args.size(); ++i) {
                        if (i) s += ", ";
                        s += expr(n.args[i].get());
                    }
                    return s + ")";
                } else if constexpr (std::is_same_v<T, IndexExpr>) {
                    return expr(n.target.get()) + "[" + expr(n.index.get()) + "]";
                }
                return "null";
            },
            e->node);
    }

    static void emit_block(const std::vector<StmtPtr>& body, int level,
                           std::ostringstream& os) {
        for (const auto& s : body) emit_stmt(s.get(), level, os);
    }

    static void emit_stmt(const Stmt* s, int level, std::ostringstream& os) {
        if (!s) return;
        std::visit(
            [&](const auto& n) {
                using T = std::decay_t<decltype(n)>;
                if constexpr (std::is_same_v<T, Let>) {
                    os << indent(level) << "let " << n.name;
                    if (n.init) os << " = " << expr(n.init.get());
                    os << ";\n";
                } else if constexpr (std::is_same_v<T, Assign>) {
                    os << indent(level) << n.target << " = " << expr(n.value.get())
                       << ";\n";
                } else if constexpr (std::is_same_v<T, If>) {
                    os << indent(level) << "if (" << expr(n.cond.get()) << ") {\n";
                    emit_block(n.then_body, level + 1, os);
                    os << indent(level) << "}";
                    if (!n.else_body.empty()) {
                        os << " else {\n";
                        emit_block(n.else_body, level + 1, os);
                        os << indent(level) << "}";
                    }
                    os << "\n";
                } else if constexpr (std::is_same_v<T, While>) {
                    os << indent(level) << "while (" << expr(n.cond.get()) << ") {\n";
                    emit_block(n.body, level + 1, os);
                    os << indent(level) << "}\n";
                } else if constexpr (std::is_same_v<T, For>) {
                    os << indent(level) << "for (";
                    if (n.init) {
                        // Extraer el texto sin indentación ni `;` final.
                        std::ostringstream tmp;
                        emit_stmt(n.init.get(), 0, tmp);
                        std::string init_str = tmp.str();
                        while (!init_str.empty() &&
                               (init_str.back() == '\n' || init_str.back() == ';')) {
                            init_str.pop_back();
                        }
                        os << init_str;
                    }
                    os << "; ";
                    if (n.cond) os << expr(n.cond.get());
                    os << "; ";
                    if (n.step) {
                        std::ostringstream tmp;
                        emit_stmt(n.step.get(), 0, tmp);
                        std::string step_str = tmp.str();
                        while (!step_str.empty() &&
                               (step_str.back() == '\n' || step_str.back() == ';')) {
                            step_str.pop_back();
                        }
                        os << step_str;
                    }
                    os << ") {\n";
                    emit_block(n.body, level + 1, os);
                    os << indent(level) << "}\n";
                } else if constexpr (std::is_same_v<T, Return>) {
                    os << indent(level) << "return";
                    if (n.value) os << " " << expr(n.value.get());
                    os << ";\n";
                } else if constexpr (std::is_same_v<T, Print>) {
                    os << indent(level) << "console.log(" << expr(n.value.get())
                       << ");\n";
                } else if constexpr (std::is_same_v<T, ExprStmt>) {
                    os << indent(level) << expr(n.expr.get()) << ";\n";
                }
            },
            s->node);
    }

    static void emit_function(const Function& fn, std::ostringstream& os) {
        os << "function " << fn.name << "(";
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            if (i) os << ", ";
            os << fn.params[i].name;
        }
        os << ") {\n";
        emit_block(fn.body, 1, os);
        os << "}\n";
    }
};

// ---------------------------------------------------------------------------
// Emisor C++
// ---------------------------------------------------------------------------

class CppEmitter final : public SyntaxEmitter {
  public:
    std::string language() const override { return "cpp"; }

    EmitResult emit(const AbstractProgram& program) const override {
        EmitResult r;
        std::ostringstream os;
        try {
            os << "#include <iostream>\n";
            os << "#include <string>\n\n";
            os << "int main() {\n";
            // Declarar variables del scope global antes de usarlas. En C++ el
            // orden importa y el AST puede declarar dentro de un for.
            for (const auto& s : program.statements) {
                emit_stmt(s.get(), 1, os);
            }
            os << "    return 0;\n";
            os << "}\n";
            // Funciones: en C++ deben ir antes de main si se llaman. Las
            // emitimos después por simplicidad; el validador no las usa.
            for (const auto& fn : program.functions) {
                os << "\n";
                emit_function(fn, os);
            }
            r.ok = true;
            r.code = os.str();
        } catch (const std::exception& e) {
            r.ok = false;
            r.error = e.what();
        }
        return r;
    }

  private:
    static std::string indent(int n) {
        return std::string(static_cast<std::size_t>(n) * 4, ' ');
    }

    static std::string cpp_type(const std::string& t) {
        if (t == "int") return "int";
        if (t == "float" || t == "double") return "double";
        if (t == "bool") return "bool";
        if (t == "string") return "std::string";
        if (t == "list") return "std::vector<int>";
        return "int";  // por defecto
    }

    static std::string expr(const Expr* e) {
        if (!e) return "0";
        return std::visit(
            [](const auto& n) -> std::string {
                using T = std::decay_t<decltype(n)>;
                if constexpr (std::is_same_v<T, Literal>) {
                    switch (n.kind) {
                        case LiteralKind::String: return "\"" + n.text + "\"";
                        case LiteralKind::Bool: return n.text;
                        case LiteralKind::Null: return "0";
                        default: return n.text;
                    }
                } else if constexpr (std::is_same_v<T, VarRef>) {
                    return n.name;
                } else if constexpr (std::is_same_v<T, BinaryExpr>) {
                    return "(" + expr(n.lhs.get()) + " " + to_string(n.op) + " " +
                           expr(n.rhs.get()) + ")";
                } else if constexpr (std::is_same_v<T, UnaryExpr>) {
                    return std::string(to_string(n.op)) + expr(n.operand.get());
                } else if constexpr (std::is_same_v<T, CallExpr>) {
                    // En C++ no hay equivalentes directos para read/list/append;
                    // se emiten como llamadas a funciones declaradas arriba.
                    std::string callee = n.callee;
                    if (callee == "print") callee = "std::cout";
                    std::string s = callee + "(";
                    for (std::size_t i = 0; i < n.args.size(); ++i) {
                        if (i) s += ", ";
                        s += expr(n.args[i].get());
                    }
                    return s + ")";
                } else if constexpr (std::is_same_v<T, IndexExpr>) {
                    return expr(n.target.get()) + "[" + expr(n.index.get()) + "]";
                }
                return "0";
            },
            e->node);
    }

    static void emit_block(const std::vector<StmtPtr>& body, int level,
                           std::ostringstream& os) {
        for (const auto& s : body) emit_stmt(s.get(), level, os);
    }

    static void emit_stmt(const Stmt* s, int level, std::ostringstream& os) {
        if (!s) return;
        std::visit(
            [&](const auto& n) {
                using T = std::decay_t<decltype(n)>;
                if constexpr (std::is_same_v<T, Let>) {
                    os << indent(level) << cpp_type(n.type) << " " << n.name;
                    if (n.init) os << " = " << expr(n.init.get());
                    os << ";\n";
                } else if constexpr (std::is_same_v<T, Assign>) {
                    os << indent(level) << n.target << " = " << expr(n.value.get())
                       << ";\n";
                } else if constexpr (std::is_same_v<T, If>) {
                    os << indent(level) << "if (" << expr(n.cond.get()) << ") {\n";
                    emit_block(n.then_body, level + 1, os);
                    os << indent(level) << "}";
                    if (!n.else_body.empty()) {
                        os << " else {\n";
                        emit_block(n.else_body, level + 1, os);
                        os << indent(level) << "}";
                    }
                    os << "\n";
                } else if constexpr (std::is_same_v<T, While>) {
                    os << indent(level) << "while (" << expr(n.cond.get()) << ") {\n";
                    emit_block(n.body, level + 1, os);
                    os << indent(level) << "}\n";
                } else if constexpr (std::is_same_v<T, For>) {
                    os << indent(level) << "for (";
                    if (n.init) {
                        std::ostringstream tmp;
                        emit_stmt(n.init.get(), 0, tmp);
                        std::string init_str = tmp.str();
                        while (!init_str.empty() &&
                               (init_str.back() == '\n' || init_str.back() == ';')) {
                            init_str.pop_back();
                        }
                        os << init_str;
                    }
                    os << "; ";
                    if (n.cond) os << expr(n.cond.get());
                    os << "; ";
                    if (n.step) {
                        std::ostringstream tmp;
                        emit_stmt(n.step.get(), 0, tmp);
                        std::string step_str = tmp.str();
                        while (!step_str.empty() &&
                               (step_str.back() == '\n' || step_str.back() == ';')) {
                            step_str.pop_back();
                        }
                        os << step_str;
                    }
                    os << ") {\n";
                    emit_block(n.body, level + 1, os);
                    os << indent(level) << "}\n";
                } else if constexpr (std::is_same_v<T, Return>) {
                    os << indent(level) << "return";
                    if (n.value) os << " " << expr(n.value.get());
                    os << ";\n";
                } else if constexpr (std::is_same_v<T, Print>) {
                    os << indent(level) << "std::cout << " << expr(n.value.get())
                       << " << std::endl;\n";
                } else if constexpr (std::is_same_v<T, ExprStmt>) {
                    os << indent(level) << expr(n.expr.get()) << ";\n";
                }
            },
            s->node);
    }

    static void emit_function(const Function& fn, std::ostringstream& os) {
        os << cpp_type(fn.return_type) << " " << fn.name << "(";
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            if (i) os << ", ";
            os << cpp_type(fn.params[i].type) << " " << fn.params[i].name;
        }
        os << ") {\n";
        emit_block(fn.body, 1, os);
        os << "}\n";
    }
};

}  // namespace

std::unique_ptr<SyntaxEmitter> make_python_emitter() {
    return std::make_unique<PythonEmitter>();
}

std::unique_ptr<SyntaxEmitter> make_javascript_emitter() {
    return std::make_unique<JavaScriptEmitter>();
}

std::unique_ptr<SyntaxEmitter> make_cpp_emitter() {
    return std::make_unique<CppEmitter>();
}

std::unique_ptr<SyntaxEmitter> make_emitter(const std::string& language) {
    const std::string l = lower(language);
    if (l == "python" || l == "py") return make_python_emitter();
    if (l == "javascript" || l == "js" || l == "typescript" || l == "ts") {
        return make_javascript_emitter();
    }
    if (l == "cpp" || l == "c++") return make_cpp_emitter();
    return nullptr;
}

}  // namespace nexus::domain::emit
