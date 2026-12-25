#pragma once

// Verificador externo — cierra el ciclo síntesis→verificación.
//
// El emisor produce código; este módulo comprueba que sea válido usando el
// compilador/intérprete real del lenguaje cuando está disponible. Si no lo
// está, devuelve `available=false` en vez de fingir que verificó.
//
// Es la pieza que convierte "creo que es válido" en "es válido".

#include <string>

namespace nexus::domain::emit {

struct VerifyResult {
    bool available{false};  // false si el verificador no está en el sistema
    bool ok{false};         // true solo si el código pasó la verificación
    std::string detail;     // mensaje del verificador o motivo de no disponibilidad
};

// Verifica código Python con `python -c "import ast,sys; ast.parse(sys.stdin.read())"`.
[[nodiscard]] VerifyResult verify_python(const std::string& code);

// Verifica código JavaScript con `node --check`.
[[nodiscard]] VerifyResult verify_javascript(const std::string& code);

// Verifica código C++ con `g++ -fsyntax-only`.
[[nodiscard]] VerifyResult verify_cpp(const std::string& code);

// Despacha por nombre de lenguaje. Devuelve available=false si el lenguaje
// no tiene verificador implementado.
[[nodiscard]] VerifyResult verify(const std::string& language, const std::string& code);

}  // namespace nexus::domain::emit
