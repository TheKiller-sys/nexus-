#pragma once

// AbstractProgram — AST independiente de lenguaje (§Fase 1 del plan de
// desacoplar semántica de sintaxis).
//
// NEXUS construye este árbol resolviendo LÓGICA, no sintaxis. Los emisores
// (PythonEmitter, JsEmitter, CppEmitter) lo recorren y emiten texto. El árbol
// no contiene ninguna decisión de superficie: ni `;`, ni `{}`, ni `:`.
//
// Regla de diseño: si un nodo necesita saber el lenguaje para representarse,
// el nodo está mal. Toda la información de superficie vive en el emisor.

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace nexus::abstract {

// ---------------------------------------------------------------------------
// Expresiones
// ---------------------------------------------------------------------------

enum class LiteralKind { Int, Float, String, Bool, Null };

struct Literal;
struct VarRef;
struct BinaryExpr;
struct UnaryExpr;
struct CallExpr;
struct IndexExpr;

using ExprPtr = std::shared_ptr<const struct Expr>;

struct Literal {
    LiteralKind kind{LiteralKind::Int};
    std::string text;  // valor tal cual, sin comillas para String
};

struct VarRef {
    std::string name;
};

enum class BinaryOp {
    Add, Sub, Mul, Div, Mod,
    Eq, Ne, Lt, Gt, Le, Ge,
    And, Or,
};

[[nodiscard]] const char* to_string(BinaryOp op) noexcept;

struct BinaryExpr {
    BinaryOp op{BinaryOp::Add};
    ExprPtr lhs;
    ExprPtr rhs;
};

enum class UnaryOp { Not, Neg };

[[nodiscard]] const char* to_string(UnaryOp op) noexcept;

struct UnaryExpr {
    UnaryOp op{UnaryOp::Not};
    ExprPtr operand;
};

struct CallExpr {
    std::string callee;
    std::vector<ExprPtr> args;
};

struct IndexExpr {
    ExprPtr target;
    ExprPtr index;
};

// El nodo de expresión es un variant. `Expr` envuelve el variant para poder
// usar shared_ptr<const Expr> sin repetir el tipo en cada nodo.
struct Expr {
    std::variant<Literal, VarRef, BinaryExpr, UnaryExpr, CallExpr, IndexExpr> node;
};

// Helpers de construcción. Mantienen el código del ProblemSolver legible.
ExprPtr make_int(long long v);
ExprPtr make_float(double v);
ExprPtr make_string(const std::string& v);
ExprPtr make_bool(bool v);
ExprPtr make_null();
ExprPtr make_var(const std::string& name);
ExprPtr make_binary(BinaryOp op, ExprPtr lhs, ExprPtr rhs);
ExprPtr make_unary(UnaryOp op, ExprPtr operand);
ExprPtr make_call(const std::string& callee, std::vector<ExprPtr> args = {});
ExprPtr make_index(ExprPtr target, ExprPtr index);

// ---------------------------------------------------------------------------
// Sentencias
// ---------------------------------------------------------------------------

struct Let;
struct Assign;
struct If;
struct While;
struct For;
struct Return;
struct Print;
struct ExprStmt;

using StmtPtr = std::shared_ptr<const struct Stmt>;

struct Let {
    std::string name;
    std::string type;  // vacío si el lenguaje no necesita tipo
    ExprPtr init;      // puede ser nullptr (declaración sin inicializador)
};

struct Assign {
    std::string target;
    ExprPtr value;
};

struct If {
    ExprPtr cond;
    std::vector<StmtPtr> then_body;
    std::vector<StmtPtr> else_body;  // vacío si no hay else
};

struct While {
    ExprPtr cond;
    std::vector<StmtPtr> body;
};

// For estilo C: init (sentencia opcional), cond (expresión opcional), step
// (sentencia opcional), body. Los emisores deciden cómo representarlo: Python
// puede convertirlo a `while` si no encaja en `range`.
struct For {
    StmtPtr init;
    ExprPtr cond;
    StmtPtr step;
    std::vector<StmtPtr> body;
};

struct Return {
    ExprPtr value;  // nullptr si return sin valor
};

struct Print {
    ExprPtr value;
};

struct ExprStmt {
    ExprPtr expr;
};

struct Stmt {
    std::variant<Let, Assign, If, While, For, Return, Print, ExprStmt> node;
};

StmtPtr make_let(const std::string& name, ExprPtr init, const std::string& type = "");
StmtPtr make_assign(const std::string& target, ExprPtr value);
StmtPtr make_if(ExprPtr cond, std::vector<StmtPtr> then_body,
                std::vector<StmtPtr> else_body = {});
StmtPtr make_while(ExprPtr cond, std::vector<StmtPtr> body);
StmtPtr make_for(StmtPtr init, ExprPtr cond, StmtPtr step, std::vector<StmtPtr> body);
StmtPtr make_return(ExprPtr value);
StmtPtr make_print(ExprPtr value);
StmtPtr make_expr_stmt(ExprPtr expr);

// ---------------------------------------------------------------------------
// Programa y funciones
// ---------------------------------------------------------------------------

// Un parámetro de función. `type` vacío si el lenguaje no lo necesita.
struct Param {
    std::string name;
    std::string type;
};

struct Function {
    std::string name;
    std::vector<Param> params;
    std::string return_type;
    std::vector<StmtPtr> body;
};

// El programa abstracto completo. Puede contener funciones y un bloque de
// sentencias de nivel superior (el "main" implícito).
struct AbstractProgram {
    std::vector<Function> functions;
    std::vector<StmtPtr> statements;

    [[nodiscard]] bool empty() const noexcept {
        return functions.empty() && statements.empty();
    }
};

// ---------------------------------------------------------------------------
// Validación estructural
// ---------------------------------------------------------------------------

// Un problema detectado al validar el árbol. `path` describe dónde ocurrió
// (por ejemplo "main.if[0].then[1]") para que el diagnóstico sea utilizable.
struct ValidationIssue {
    std::string path;
    std::string message;
};

struct ValidationReport {
    bool ok{true};
    std::vector<ValidationIssue> issues;

    void add(const std::string& path, const std::string& message) {
        ok = false;
        issues.push_back({path, message});
    }
};

// Valida el árbol: variables declaradas antes de usarse, retorno solo dentro
// de función, condiciones no nulas, bucles con cuerpo, etc.
//
// No valida tipos de forma profunda (el AST no tiene sistema de tipos). Sí
// detecta los errores estructurales que harían que un emisor produjera código
// sin sentido.
[[nodiscard]] ValidationReport validate(const AbstractProgram& program);

// ---------------------------------------------------------------------------
// Impresión legible (para trazabilidad y tests)
// ---------------------------------------------------------------------------

// Representación textual del árbol, independiente de lenguaje. Sirve para
// depurar y para que los tests comparen estructuras sin depender de la
// sintaxis emitida.
[[nodiscard]] std::string describe(const AbstractProgram& program);

}  // namespace nexus::abstract
