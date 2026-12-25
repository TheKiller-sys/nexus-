#include "domain_knowledge/abstract_program.hpp"

#include <sstream>
#include <unordered_set>

namespace nexus::abstract {

const char* to_string(BinaryOp op) noexcept {
    switch (op) {
        case BinaryOp::Add: return "+";
        case BinaryOp::Sub: return "-";
        case BinaryOp::Mul: return "*";
        case BinaryOp::Div: return "/";
        case BinaryOp::Mod: return "%";
        case BinaryOp::Eq: return "==";
        case BinaryOp::Ne: return "!=";
        case BinaryOp::Lt: return "<";
        case BinaryOp::Gt: return ">";
        case BinaryOp::Le: return "<=";
        case BinaryOp::Ge: return ">=";
        case BinaryOp::And: return "&&";
        case BinaryOp::Or: return "||";
    }
    return "?";
}

const char* to_string(UnaryOp op) noexcept {
    switch (op) {
        case UnaryOp::Not: return "!";
        case UnaryOp::Neg: return "-";
    }
    return "?";
}

// ---------------------------------------------------------------------------
// Helpers de construcción
// ---------------------------------------------------------------------------

ExprPtr make_int(long long v) {
    auto e = std::make_shared<Expr>();
    e->node = Literal{LiteralKind::Int, std::to_string(v)};
    return e;
}

ExprPtr make_float(double v) {
    auto e = std::make_shared<Expr>();
    std::ostringstream os;
    os << v;
    e->node = Literal{LiteralKind::Float, os.str()};
    return e;
}

ExprPtr make_string(const std::string& v) {
    auto e = std::make_shared<Expr>();
    e->node = Literal{LiteralKind::String, v};
    return e;
}

ExprPtr make_bool(bool v) {
    auto e = std::make_shared<Expr>();
    e->node = Literal{LiteralKind::Bool, v ? "true" : "false"};
    return e;
}

ExprPtr make_null() {
    auto e = std::make_shared<Expr>();
    e->node = Literal{LiteralKind::Null, "null"};
    return e;
}

ExprPtr make_var(const std::string& name) {
    auto e = std::make_shared<Expr>();
    e->node = VarRef{name};
    return e;
}

ExprPtr make_binary(BinaryOp op, ExprPtr lhs, ExprPtr rhs) {
    auto e = std::make_shared<Expr>();
    e->node = BinaryExpr{op, std::move(lhs), std::move(rhs)};
    return e;
}

ExprPtr make_unary(UnaryOp op, ExprPtr operand) {
    auto e = std::make_shared<Expr>();
    e->node = UnaryExpr{op, std::move(operand)};
    return e;
}

ExprPtr make_call(const std::string& callee, std::vector<ExprPtr> args) {
    auto e = std::make_shared<Expr>();
    e->node = CallExpr{callee, std::move(args)};
    return e;
}

ExprPtr make_index(ExprPtr target, ExprPtr index) {
    auto e = std::make_shared<Expr>();
    e->node = IndexExpr{std::move(target), std::move(index)};
    return e;
}

StmtPtr make_let(const std::string& name, ExprPtr init, const std::string& type) {
    auto s = std::make_shared<Stmt>();
    s->node = Let{name, type, std::move(init)};
    return s;
}

StmtPtr make_assign(const std::string& target, ExprPtr value) {
    auto s = std::make_shared<Stmt>();
    s->node = Assign{target, std::move(value)};
    return s;
}

StmtPtr make_if(ExprPtr cond, std::vector<StmtPtr> then_body,
                std::vector<StmtPtr> else_body) {
    auto s = std::make_shared<Stmt>();
    s->node = If{std::move(cond), std::move(then_body), std::move(else_body)};
    return s;
}

StmtPtr make_while(ExprPtr cond, std::vector<StmtPtr> body) {
    auto s = std::make_shared<Stmt>();
    s->node = While{std::move(cond), std::move(body)};
    return s;
}

StmtPtr make_for(StmtPtr init, ExprPtr cond, StmtPtr step, std::vector<StmtPtr> body) {
    auto s = std::make_shared<Stmt>();
    s->node = For{std::move(init), std::move(cond), std::move(step), std::move(body)};
    return s;
}

StmtPtr make_return(ExprPtr value) {
    auto s = std::make_shared<Stmt>();
    s->node = Return{std::move(value)};
    return s;
}

StmtPtr make_print(ExprPtr value) {
    auto s = std::make_shared<Stmt>();
    s->node = Print{std::move(value)};
    return s;
}

StmtPtr make_expr_stmt(ExprPtr expr) {
    auto s = std::make_shared<Stmt>();
    s->node = ExprStmt{std::move(expr)};
    return s;
}

// ---------------------------------------------------------------------------
// Validación
// ---------------------------------------------------------------------------

namespace {

// Contexto de validación: qué variables están declaradas en cada punto.
struct Scope {
    std::unordered_set<std::string> names;

    bool declares(const std::string& n) const { return names.count(n) > 0; }
    void declare(const std::string& n) { names.insert(n); }
};

void validate_expr(const Expr* e, const Scope& scope, const std::string& path,
                   ValidationReport& rep, bool inside_function);

void validate_stmt(const Stmt* s, Scope& scope, const std::string& path,
                   ValidationReport& rep, bool inside_function);

void validate_block(const std::vector<StmtPtr>& stmts, Scope& scope,
                    const std::string& path, ValidationReport& rep,
                    bool inside_function) {
    for (std::size_t i = 0; i < stmts.size(); ++i) {
        validate_stmt(stmts[i].get(), scope, path + "[" + std::to_string(i) + "]",
                      rep, inside_function);
    }
}

void validate_expr(const Expr* e, const Scope& scope, const std::string& path,
                   ValidationReport& rep, bool inside_function) {
    (void)inside_function;
    if (!e) {
        rep.add(path, "expresion nula");
        return;
    }
    std::visit(
        [&](const auto& n) {
            using T = std::decay_t<decltype(n)>;
            if constexpr (std::is_same_v<T, Literal>) {
                // nada que validar
            } else if constexpr (std::is_same_v<T, VarRef>) {
                if (n.name.empty()) {
                    rep.add(path, "referencia a variable con nombre vacio");
                } else if (!scope.declares(n.name)) {
                    // Puede ser una función o un global; no lo marcamos como
                    // error duro. El emisor decidirá si necesita declararlo.
                }
            } else if constexpr (std::is_same_v<T, BinaryExpr>) {
                validate_expr(n.lhs.get(), scope, path + ".lhs", rep, inside_function);
                validate_expr(n.rhs.get(), scope, path + ".rhs", rep, inside_function);
            } else if constexpr (std::is_same_v<T, UnaryExpr>) {
                validate_expr(n.operand.get(), scope, path + ".operand", rep,
                              inside_function);
            } else if constexpr (std::is_same_v<T, CallExpr>) {
                if (n.callee.empty()) {
                    rep.add(path, "llamada sin nombre de funcion");
                }
                for (std::size_t i = 0; i < n.args.size(); ++i) {
                    validate_expr(n.args[i].get(), scope,
                                  path + ".arg[" + std::to_string(i) + "]", rep,
                                  inside_function);
                }
            } else if constexpr (std::is_same_v<T, IndexExpr>) {
                validate_expr(n.target.get(), scope, path + ".target", rep,
                              inside_function);
                validate_expr(n.index.get(), scope, path + ".index", rep,
                              inside_function);
            }
        },
        e->node);
}

void validate_stmt(const Stmt* s, Scope& scope, const std::string& path,
                   ValidationReport& rep, bool inside_function) {
    if (!s) {
        rep.add(path, "sentencia nula");
        return;
    }
    std::visit(
        [&](const auto& n) {
            using T = std::decay_t<decltype(n)>;
            if constexpr (std::is_same_v<T, Let>) {
                if (n.name.empty()) {
                    rep.add(path, "declaracion sin nombre");
                }
                if (n.init) {
                    validate_expr(n.init.get(), scope, path + ".init", rep,
                                  inside_function);
                }
                scope.declare(n.name);
            } else if constexpr (std::is_same_v<T, Assign>) {
                if (n.target.empty()) {
                    rep.add(path, "asignacion sin destino");
                }
                validate_expr(n.value.get(), scope, path + ".value", rep,
                              inside_function);
            } else if constexpr (std::is_same_v<T, If>) {
                validate_expr(n.cond.get(), scope, path + ".cond", rep,
                              inside_function);
                if (n.then_body.empty()) {
                    rep.add(path, "if sin cuerpo then");
                }
                // Cada rama tiene su propio scope hijo: lo que se declara
                // dentro de un if no escapa fuera.
                Scope then_scope = scope;
                validate_block(n.then_body, then_scope, path + ".then", rep,
                               inside_function);
                Scope else_scope = scope;
                validate_block(n.else_body, else_scope, path + ".else", rep,
                               inside_function);
            } else if constexpr (std::is_same_v<T, While>) {
                validate_expr(n.cond.get(), scope, path + ".cond", rep,
                              inside_function);
                if (n.body.empty()) {
                    rep.add(path, "while sin cuerpo");
                }
                Scope body_scope = scope;
                validate_block(n.body, body_scope, path + ".body", rep,
                               inside_function);
            } else if constexpr (std::is_same_v<T, For>) {
                Scope for_scope = scope;
                if (n.init) {
                    validate_stmt(n.init.get(), for_scope, path + ".init", rep,
                                  inside_function);
                }
                if (n.cond) {
                    validate_expr(n.cond.get(), for_scope, path + ".cond", rep,
                                  inside_function);
                }
                if (n.step) {
                    validate_stmt(n.step.get(), for_scope, path + ".step", rep,
                                  inside_function);
                }
                if (n.body.empty()) {
                    rep.add(path, "for sin cuerpo");
                }
                validate_block(n.body, for_scope, path + ".body", rep,
                               inside_function);
            } else if constexpr (std::is_same_v<T, Return>) {
                if (!inside_function) {
                    rep.add(path, "return fuera de funcion");
                }
                if (n.value) {
                    validate_expr(n.value.get(), scope, path + ".value", rep,
                                  inside_function);
                }
            } else if constexpr (std::is_same_v<T, Print>) {
                validate_expr(n.value.get(), scope, path + ".value", rep,
                              inside_function);
            } else if constexpr (std::is_same_v<T, ExprStmt>) {
                validate_expr(n.expr.get(), scope, path + ".expr", rep,
                              inside_function);
            }
        },
        s->node);
}

}  // namespace

ValidationReport validate(const AbstractProgram& program) {
    ValidationReport rep;

    if (program.empty()) {
        rep.add("program", "programa vacio: no hay funciones ni sentencias");
        return rep;
    }

    // Sentencias de nivel superior: scope global.
    Scope global;
    validate_block(program.statements, global, "main", rep, false);

    // Funciones: cada una con su propio scope que incluye los parámetros.
    for (std::size_t i = 0; i < program.functions.size(); ++i) {
        const auto& fn = program.functions[i];
        const std::string path = "fn[" + std::to_string(i) + "]:" + fn.name;
        if (fn.name.empty()) {
            rep.add(path, "funcion sin nombre");
        }
        Scope fn_scope = global;
        for (const auto& p : fn.params) {
            if (p.name.empty()) {
                rep.add(path, "parametro sin nombre");
            }
            fn_scope.declare(p.name);
        }
        if (fn.body.empty()) {
            rep.add(path, "funcion sin cuerpo");
        }
        validate_block(fn.body, fn_scope, path, rep, true);
    }

    return rep;
}

// ---------------------------------------------------------------------------
// Descripción textual
// ---------------------------------------------------------------------------

namespace {

std::string describe_expr(const Expr* e);

std::string describe_expr(const Expr* e) {
    if (!e) return "<null>";
    return std::visit(
        [](const auto& n) -> std::string {
            using T = std::decay_t<decltype(n)>;
            if constexpr (std::is_same_v<T, Literal>) {
                if (n.kind == LiteralKind::String) return "\"" + n.text + "\"";
                return n.text;
            } else if constexpr (std::is_same_v<T, VarRef>) {
                return n.name;
            } else if constexpr (std::is_same_v<T, BinaryExpr>) {
                return "(" + describe_expr(n.lhs.get()) + " " + to_string(n.op) +
                       " " + describe_expr(n.rhs.get()) + ")";
            } else if constexpr (std::is_same_v<T, UnaryExpr>) {
                return std::string(to_string(n.op)) + describe_expr(n.operand.get());
            } else if constexpr (std::is_same_v<T, CallExpr>) {
                std::string s = n.callee + "(";
                for (std::size_t i = 0; i < n.args.size(); ++i) {
                    if (i) s += ", ";
                    s += describe_expr(n.args[i].get());
                }
                return s + ")";
            } else if constexpr (std::is_same_v<T, IndexExpr>) {
                return describe_expr(n.target.get()) + "[" +
                       describe_expr(n.index.get()) + "]";
            }
            return "?";
        },
        e->node);
}

void describe_block(const std::vector<StmtPtr>& stmts, int indent, std::ostringstream& os);

void describe_stmt(const Stmt* s, int indent, std::ostringstream& os) {
    const std::string pad(static_cast<std::size_t>(indent) * 2, ' ');
    if (!s) {
        os << pad << "<null stmt>\n";
        return;
    }
    std::visit(
        [&](const auto& n) {
            using T = std::decay_t<decltype(n)>;
            if constexpr (std::is_same_v<T, Let>) {
                os << pad << "LET " << n.name;
                if (!n.type.empty()) os << ": " << n.type;
                if (n.init) os << " = " << describe_expr(n.init.get());
                os << "\n";
            } else if constexpr (std::is_same_v<T, Assign>) {
                os << pad << "ASSIGN " << n.target << " = "
                   << describe_expr(n.value.get()) << "\n";
            } else if constexpr (std::is_same_v<T, If>) {
                os << pad << "IF " << describe_expr(n.cond.get()) << "\n";
                describe_block(n.then_body, indent + 1, os);
                if (!n.else_body.empty()) {
                    os << pad << "ELSE\n";
                    describe_block(n.else_body, indent + 1, os);
                }
            } else if constexpr (std::is_same_v<T, While>) {
                os << pad << "WHILE " << describe_expr(n.cond.get()) << "\n";
                describe_block(n.body, indent + 1, os);
            } else if constexpr (std::is_same_v<T, For>) {
                os << pad << "FOR\n";
                if (n.init) {
                    os << pad << "  INIT:\n";
                    describe_stmt(n.init.get(), indent + 2, os);
                }
                if (n.cond) {
                    os << pad << "  COND: " << describe_expr(n.cond.get()) << "\n";
                }
                if (n.step) {
                    os << pad << "  STEP:\n";
                    describe_stmt(n.step.get(), indent + 2, os);
                }
                os << pad << "  BODY:\n";
                describe_block(n.body, indent + 2, os);
            } else if constexpr (std::is_same_v<T, Return>) {
                os << pad << "RETURN";
                if (n.value) os << " " << describe_expr(n.value.get());
                os << "\n";
            } else if constexpr (std::is_same_v<T, Print>) {
                os << pad << "PRINT " << describe_expr(n.value.get()) << "\n";
            } else if constexpr (std::is_same_v<T, ExprStmt>) {
                os << pad << "EXPR " << describe_expr(n.expr.get()) << "\n";
            }
        },
        s->node);
}

void describe_block(const std::vector<StmtPtr>& stmts, int indent, std::ostringstream& os) {
    for (const auto& s : stmts) describe_stmt(s.get(), indent, os);
}

}  // namespace

std::string describe(const AbstractProgram& program) {
    std::ostringstream os;
    for (const auto& fn : program.functions) {
        os << "FUNCTION " << fn.name << "(";
        for (std::size_t i = 0; i < fn.params.size(); ++i) {
            if (i) os << ", ";
            os << fn.params[i].name;
            if (!fn.params[i].type.empty()) os << ": " << fn.params[i].type;
        }
        os << ")";
        if (!fn.return_type.empty()) os << " -> " << fn.return_type;
        os << "\n";
        describe_block(fn.body, 1, os);
    }
    if (!program.statements.empty()) {
        os << "MAIN\n";
        describe_block(program.statements, 1, os);
    }
    return os.str();
}

}  // namespace nexus::abstract
