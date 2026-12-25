#pragma once

// ComposableShapeIR — piezas operacionales reutilizables y combinables.
//
// El problema que resuelve: hoy ProblemSolver tiene 8 shapes, cada uno
// produce un AbstractProgram completo. Eso no compone: un shape es una
// solución entera, no una pieza.
//
// Aquí cada shape es una operación abstracta con puertos tipados. Se puede
// conectar la salida de uno con la entrada de otro si los tipos encajan.
// La solución final se construye componiendo, no eligiendo.
//
// Categorías (del plan §3):
//   Input      — recibir datos
//   Transform  — transformar un valor
//   Select     — filtrar por condición
//   Repeat     — iterar sobre un rango o colección
//   Accumulate — combinar valores en un acumulador
//   Output     — producir un resultado
//   Compare    — comparar dos valores
//
// Un shape NO es una plantilla de código. Es una estructura operacional que
// sabe materializarse a AbstractProgram. La materialización es determinista.

#include "domain_knowledge/abstract_program.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace nexus::domain::composable {

/// Categoría operacional. Determina qué shapes pueden combinarse.
enum class ShapeCategory {
    Input,
    Transform,
    Select,
    Repeat,
    Accumulate,
    Output,
    Compare,
};

[[nodiscard]] const char* to_string(ShapeCategory c) noexcept;

/// Un puerto de entrada o salida de un shape. El tipo es una etiqueta
/// abstracta ("int", "list<int>", "bool", "any"). Sin tipos reales: la
/// materialización decide el tipo concreto por lenguaje.
struct ShapePort {
    std::string name;
    std::string type{"any"};
    bool required{true};

    friend bool operator==(const ShapePort& a, const ShapePort& b) noexcept {
        return a.name == b.name && a.type == b.type && a.required == b.required;
    }
};

/// Valores ligados a los puertos en el momento de materializar.
using Binding = std::map<std::string, std::string>;

/// Definición de un shape componible.
struct ComposableShape {
    std::string id;                     ///< "repeat", "select", "accumulate"
    ShapeCategory category{ShapeCategory::Transform};
    std::vector<ShapePort> inputs;
    std::vector<ShapePort> outputs;
    std::vector<std::string> preconditions;   ///< lo que debe cumplirse antes
    std::vector<std::string> postconditions;  ///< lo que garantiza después

    /// Construye el AbstractProgram correspondiente. Determinista: mismo
    /// binding -> mismo AST. Si faltan bindings requeridos, devuelve nullopt.
    std::function<std::optional<abstract::AbstractProgram>(const Binding&)> materialize;
};

/// Resultado de intentar conectar dos shapes.
struct ConnectionCheck {
    bool ok{false};
    std::string reason;                 ///< por qué falló, si falló
    std::string output_port;            ///< puerto de A que se conecta
    std::string input_port;             ///< puerto de B que recibe
};

/// Verifica si la salida de `from` puede alimentar la entrada de `to`.
/// Criterio: existe al menos un output de `from` cuyo tipo coincide con un
/// input de `to`, o alguno de los dos es "any".
[[nodiscard]] ConnectionCheck can_connect(const ComposableShape& from,
                                          const ComposableShape& to);

/// Catálogo de shapes disponibles. Se construye una vez y se consulta.
class ShapeCatalog {
public:
    ShapeCatalog();

    [[nodiscard]] const ComposableShape* find(const std::string& id) const;
    [[nodiscard]] std::vector<const ComposableShape*> by_category(ShapeCategory c) const;
    [[nodiscard]] std::vector<const ComposableShape*> all() const;
    [[nodiscard]] std::size_t size() const noexcept { return shapes_.size(); }

private:
    std::vector<ComposableShape> shapes_;
    void register_shape(ComposableShape shape);
};

/// Construye el catálogo estándar con los 8 shapes del plan más los
/// primitivos que permiten componerlos.
[[nodiscard]] const ShapeCatalog& standard_catalog();

}  // namespace nexus::domain::composable
