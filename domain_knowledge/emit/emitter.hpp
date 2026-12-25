#pragma once

// SyntaxEmitter — interfaz común de los backends de emisión.
//
// Un emisor recorre un AbstractProgram y produce código para un lenguaje.
// Es deliberadamente tonto: no decide estructura, no crea nodos, no corrige
// lógica. Solo traduce estructura a superficie.
//
// Si un emisor produce código inválido, es un bug del emisor, no del AST.
// Esa es la ventaja de separar semántica de sintaxis.

#include <memory>
#include <string>

#include "domain_knowledge/abstract_program.hpp"

namespace nexus::domain::emit {

// Resultado de emitir. `ok=false` con `error` cuando el AST contiene algo que
// el lenguaje no puede expresar (por ejemplo, un `for` de C en Python sin
// traducción posible).
struct EmitResult {
    bool ok{false};
    std::string code;
    std::string error;
};

class SyntaxEmitter {
  public:
    virtual ~SyntaxEmitter() = default;

    // Nombre del lenguaje: "python", "javascript", "cpp".
    [[nodiscard]] virtual std::string language() const = 0;

    // Emite el programa completo.
    [[nodiscard]] virtual EmitResult emit(const abstract::AbstractProgram& program) const = 0;
};

// Emisores concretos. Se devuelven como unique_ptr para que el llamador no
// dependa de la clase concreta.
[[nodiscard]] std::unique_ptr<SyntaxEmitter> make_python_emitter();
[[nodiscard]] std::unique_ptr<SyntaxEmitter> make_javascript_emitter();
[[nodiscard]] std::unique_ptr<SyntaxEmitter> make_cpp_emitter();

// Devuelve el emisor para un lenguaje por nombre. Acepta alias: "py",
// "python", "js", "javascript", "ts", "typescript", "cpp", "c++".
// Devuelve nullptr si el lenguaje no está soportado.
[[nodiscard]] std::unique_ptr<SyntaxEmitter> make_emitter(const std::string& language);

}  // namespace nexus::domain::emit
