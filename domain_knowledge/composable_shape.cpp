#include "domain_knowledge/composable_shape.hpp"

#include <algorithm>

namespace nexus::domain::composable {
namespace {

using abstract::ExprPtr;
using abstract::StmtPtr;
namespace ab = abstract;

// --- Helpers de binding -----------------------------------------------------

std::string get(const Binding& b, const std::string& key, const std::string& fallback = "") {
    auto it = b.find(key);
    return it == b.end() ? fallback : it->second;
}

long long get_int(const Binding& b, const std::string& key, long long fallback) {
    auto it = b.find(key);
    if (it == b.end() || it->second.empty()) return fallback;
    try {
        return std::stoll(it->second);
    } catch (...) {
        return fallback;
    }
}

bool has(const Binding& b, const std::string& key) {
    auto it = b.find(key);
    return it != b.end() && !it->second.empty();
}

// --- Materializadores -------------------------------------------------------

// repeat_range: for (i = from; i <= to; i++) { body }
// El cuerpo por defecto imprime el contador.
std::optional<ab::AbstractProgram> materialize_repeat_range(const Binding& b) {
    const long long from = get_int(b, "from", 1);
    const long long to = get_int(b, "to", 10);
    const std::string var = get(b, "var", "i");
    if (to < from) return std::nullopt;

    ab::AbstractProgram program;
    auto init = ab::make_let(var, ab::make_int(from), "int");
    auto cond = ab::make_binary(ab::BinaryOp::Le, ab::make_var(var), ab::make_int(to));
    auto step = ab::make_assign(var, ab::make_binary(ab::BinaryOp::Add,
                                                     ab::make_var(var), ab::make_int(1)));
    std::vector<StmtPtr> body;
    body.push_back(ab::make_print(ab::make_var(var)));
    program.statements.push_back(ab::make_for(init, cond, step, std::move(body)));
    return program;
}

// select_even: si (x % 2 == 0) { body }
std::optional<ab::AbstractProgram> materialize_select_even(const Binding& b) {
    const std::string var = get(b, "value", "x");
    ab::AbstractProgram program;
    auto cond = ab::make_binary(ab::BinaryOp::Eq,
                                ab::make_binary(ab::BinaryOp::Mod,
                                                ab::make_var(var), ab::make_int(2)),
                                ab::make_int(0));
    std::vector<StmtPtr> body;
    body.push_back(ab::make_print(ab::make_var(var)));
    program.statements.push_back(ab::make_if(cond, std::move(body)));
    return program;
}

// select_gt: si (x > threshold) { body }
std::optional<ab::AbstractProgram> materialize_select_gt(const Binding& b) {
    const std::string var = get(b, "value", "x");
    const long long threshold = get_int(b, "threshold", 0);
    ab::AbstractProgram program;
    auto cond = ab::make_binary(ab::BinaryOp::Gt, ab::make_var(var),
                                ab::make_int(threshold));
    std::vector<StmtPtr> body;
    body.push_back(ab::make_print(ab::make_var(var)));
    program.statements.push_back(ab::make_if(cond, std::move(body)));
    return program;
}

// accumulate_sum: suma = 0; for(...) suma += i
std::optional<ab::AbstractProgram> materialize_accumulate_sum(const Binding& b) {
    const long long from = get_int(b, "from", 1);
    const long long to = get_int(b, "to", 100);
    const std::string acc = get(b, "acc", "suma");
    if (to < from) return std::nullopt;

    ab::AbstractProgram program;
    program.statements.push_back(ab::make_let(acc, ab::make_int(0), "int"));
    const std::string var = "i";
    auto init = ab::make_let(var, ab::make_int(from), "int");
    auto cond = ab::make_binary(ab::BinaryOp::Le, ab::make_var(var), ab::make_int(to));
    auto step = ab::make_assign(var, ab::make_binary(ab::BinaryOp::Add,
                                                     ab::make_var(var), ab::make_int(1)));
    std::vector<StmtPtr> body;
    body.push_back(ab::make_assign(acc, ab::make_binary(ab::BinaryOp::Add,
                                                        ab::make_var(acc),
                                                        ab::make_var(var))));
    program.statements.push_back(ab::make_for(init, cond, step, std::move(body)));
    program.statements.push_back(ab::make_print(ab::make_var(acc)));
    return program;
}

// conditional_output: si (cond) { print(text) } else { print(alt) }
std::optional<ab::AbstractProgram> materialize_conditional_output(const Binding& b) {
    const std::string var = get(b, "var", "x");
    const long long threshold = get_int(b, "threshold", 0);
    const std::string op = get(b, "op", ">");
    const std::string then_text = get(b, "then_text", "positivo");
    const std::string else_text = get(b, "else_text", "no positivo");

    ab::BinaryOp bin_op = ab::BinaryOp::Gt;
    if (op == "<") bin_op = ab::BinaryOp::Lt;
    else if (op == "==") bin_op = ab::BinaryOp::Eq;
    else if (op == "!=") bin_op = ab::BinaryOp::Ne;
    else if (op == ">=") bin_op = ab::BinaryOp::Ge;
    else if (op == "<=") bin_op = ab::BinaryOp::Le;

    ab::AbstractProgram program;
    auto cond = ab::make_binary(bin_op, ab::make_var(var), ab::make_int(threshold));
    std::vector<StmtPtr> then_body{ab::make_print(ab::make_string(then_text))};
    std::vector<StmtPtr> else_body{ab::make_print(ab::make_string(else_text))};
    program.statements.push_back(ab::make_if(cond, std::move(then_body),
                                             std::move(else_body)));
    return program;
}

// function_def: function name(params) { return a + b }
std::optional<ab::AbstractProgram> materialize_function_def(const Binding& b) {
    const std::string name = get(b, "name", "sumar");
    const std::string p1 = get(b, "p1", "a");
    const std::string p2 = get(b, "p2", "b");

    ab::AbstractProgram program;
    ab::Function fn;
    fn.name = name;
    fn.params = {{p1, "int"}, {p2, "int"}};
    fn.return_type = "int";
    fn.body.push_back(ab::make_return(
        ab::make_binary(ab::BinaryOp::Add, ab::make_var(p1), ab::make_var(p2))));
    program.functions.push_back(std::move(fn));
    return program;
}

// read_input: x = read()
std::optional<ab::AbstractProgram> materialize_read_input(const Binding& b) {
    const std::string var = get(b, "var", "entrada");
    ab::AbstractProgram program;
    program.statements.push_back(ab::make_let(var, ab::make_call("read"), "int"));
    return program;
}

// print_value: print(x)
std::optional<ab::AbstractProgram> materialize_print_value(const Binding& b) {
    const std::string var = get(b, "value", "resultado");
    ab::AbstractProgram program;
    if (has(b, "literal")) {
        program.statements.push_back(ab::make_print(ab::make_string(get(b, "literal"))));
    } else {
        program.statements.push_back(ab::make_print(ab::make_var(var)));
    }
    return program;
}

// transform_double: x = x * 2
std::optional<ab::AbstractProgram> materialize_transform_double(const Binding& b) {
    const std::string var = get(b, "value", "x");
    ab::AbstractProgram program;
    program.statements.push_back(ab::make_assign(
        var, ab::make_binary(ab::BinaryOp::Mul, ab::make_var(var), ab::make_int(2))));
    return program;
}

// compare_gt: resultado = (a > b)
std::optional<ab::AbstractProgram> materialize_compare_gt(const Binding& b) {
    const std::string a = get(b, "a", "x");
    const std::string c = get(b, "b", "y");
    const std::string out = get(b, "out", "resultado");
    ab::AbstractProgram program;
    program.statements.push_back(ab::make_let(
        out, ab::make_binary(ab::BinaryOp::Gt, ab::make_var(a), ab::make_var(c)), "bool"));
    return program;
}

}  // namespace

const char* to_string(ShapeCategory c) noexcept {
    switch (c) {
        case ShapeCategory::Input: return "input";
        case ShapeCategory::Transform: return "transform";
        case ShapeCategory::Select: return "select";
        case ShapeCategory::Repeat: return "repeat";
        case ShapeCategory::Accumulate: return "accumulate";
        case ShapeCategory::Output: return "output";
        case ShapeCategory::Compare: return "compare";
    }
    return "unknown";
}

ConnectionCheck can_connect(const ComposableShape& from, const ComposableShape& to) {
    ConnectionCheck check;
    if (from.outputs.empty()) {
        check.reason = "el shape origen no produce salida";
        return check;
    }
    if (to.inputs.empty()) {
        check.reason = "el shape destino no acepta entrada";
        return check;
    }
    for (const auto& out : from.outputs) {
        for (const auto& in : to.inputs) {
            if (out.type == in.type || out.type == "any" || in.type == "any") {
                check.ok = true;
                check.output_port = out.name;
                check.input_port = in.name;
                return check;
            }
        }
    }
    check.reason = "ningun puerto de salida encaja con un puerto de entrada";
    return check;
}

ShapeCatalog::ShapeCatalog() {
    // --- Primitivos ---------------------------------------------------------
    register_shape({
        "repeat_range", ShapeCategory::Repeat,
        {{"from", "int", false}, {"to", "int", false}, {"var", "any", false}},
        {{"iter", "int", true}},
        {"from <= to"},
        {"el contador recorre [from, to]"},
        materialize_repeat_range,
    });

    register_shape({
        "select_even", ShapeCategory::Select,
        {{"value", "int", true}},
        {{"value", "int", true}},
        {"value es numerico"},
        {"solo pasa si value es par"},
        materialize_select_even,
    });

    register_shape({
        "select_gt", ShapeCategory::Select,
        {{"value", "int", true}, {"threshold", "int", false}},
        {{"value", "int", true}},
        {"value es numerico"},
        {"solo pasa si value > threshold"},
        materialize_select_gt,
    });

    register_shape({
        "accumulate_sum", ShapeCategory::Accumulate,
        {{"from", "int", false}, {"to", "int", false}, {"acc", "any", false}},
        {{"total", "int", true}},
        {"from <= to"},
        {"total = suma de [from, to]"},
        materialize_accumulate_sum,
    });

    // `then_text` es OBLIGATORIO: la intención tiene que decir qué imprimir.
    // Sin él, el shape imprimiría un literal por defecto para cualquier
    // petición que mencione "escribe"/"imprime", incluida "escribe un servidor
    // http con websockets" — un falso positivo. Que el puerto sea required
    // obliga al solver a rechazar cuando la intención no aporta el texto.
    register_shape({
        "conditional_output", ShapeCategory::Output,
        {{"var", "any", true}, {"threshold", "int", false}, {"op", "any", false},
         {"then_text", "any", true}, {"else_text", "any", false}},
        {{"text", "any", true}},
        {"var tiene valor", "then_text no vacio"},
        {"se imprime then_text o else_text segun la condicion"},
        materialize_conditional_output,
    });

    register_shape({
        "function_def", ShapeCategory::Transform,
        {{"name", "any", false}, {"p1", "any", false}, {"p2", "any", false}},
        {{"callable", "any", true}},
        {},
        {"funcion definida con dos parametros"},
        materialize_function_def,
    });

    register_shape({
        "read_input", ShapeCategory::Input,
        {{"var", "any", false}},
        {{"value", "int", true}},
        {},
        {"var contiene la entrada leida"},
        materialize_read_input,
    });

    register_shape({
        "print_value", ShapeCategory::Output,
        {{"value", "any", false}, {"literal", "any", false}},
        {},
        {},
        {"se imprime el valor"},
        materialize_print_value,
    });

    register_shape({
        "transform_double", ShapeCategory::Transform,
        {{"value", "int", true}},
        {{"value", "int", true}},
        {"value es numerico"},
        {"value = value * 2"},
        materialize_transform_double,
    });

    register_shape({
        "compare_gt", ShapeCategory::Compare,
        {{"a", "int", true}, {"b", "int", true}},
        {{"out", "bool", true}},
        {},
        {"out = (a > b)"},
        materialize_compare_gt,
    });
}

void ShapeCatalog::register_shape(ComposableShape shape) {
    shapes_.push_back(std::move(shape));
}

const ComposableShape* ShapeCatalog::find(const std::string& id) const {
    for (const auto& s : shapes_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

std::vector<const ComposableShape*> ShapeCatalog::by_category(ShapeCategory c) const {
    std::vector<const ComposableShape*> out;
    for (const auto& s : shapes_) {
        if (s.category == c) out.push_back(&s);
    }
    return out;
}

std::vector<const ComposableShape*> ShapeCatalog::all() const {
    std::vector<const ComposableShape*> out;
    out.reserve(shapes_.size());
    for (const auto& s : shapes_) out.push_back(&s);
    return out;
}

const ShapeCatalog& standard_catalog() {
    static const ShapeCatalog kCatalog;
    return kCatalog;
}

}  // namespace nexus::domain::composable
