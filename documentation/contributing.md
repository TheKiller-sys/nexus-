# Guía de contribución

## Principios

1. **Trazabilidad sobre rendimiento.** Si una optimización rompe la capacidad de explicar una
   conclusión, no entra.
2. **Honestidad sobre fluidez.** Un `Undecidable` es mejor que una respuesta inventada.
3. **Cada motor tiene una responsabilidad.** Si un método necesita saber de otro motor, la
   lógica está mal colocada.
4. **Sin dependencias externas en el núcleo.** El `nexus_core` no debe requerir nada más allá
   de la librería estándar.

## Estructura de un subsistema

Cada subsistema sigue el mismo patrón:

```
subsistema/
  nombre.hpp        # interfaz pública, documentada
  nombre.cpp        # implementación
```

Reglas:

- Un `.hpp` por concepto principal. Nada de headers gigantes.
- La interfaz pública va primero, con comentarios `///`.
- Los detalles de implementación van en el `.cpp`, en un `namespace {}` anónimo si son
  auxiliares.
- Todo método que no muta es `const`.
- Todo getter trivial es `noexcept`.

## Añadir un motor nuevo

1. Crear el directorio y los archivos.
2. Añadir el `add_library` en `CMakeLists.txt` con sus dependencias.
3. Enlazarlo a `nexus_core`.
4. Instanciarlo en `Nexus::Nexus()`.
5. Exponerlo con un getter en `core/nexus.hpp`.
6. Escribir tests en `tests/test_<nombre>.cpp` y añadirlo a `tests/CMakeLists.txt`.

## Añadir un modo de razonamiento

1. Añadir el valor en `Inference::Mode` (`reasoning_engine/deductive.hpp`).
2. Actualizar `Inference::mode_name()`.
3. Crear `reasoning_engine/<modo>.hpp/cpp`.
4. Añadir el caso en `ReasoningEngine::reason_with()` y en `reason()`.
5. Actualizar `LanguageGenerator::realize_inference()` para verbalizarlo.
6. Test.

## Convenciones de código

- `snake_case` para funciones y variables.
- `PascalCase` para tipos.
- Miembros privados con sufijo `_`.
- Indentación de 4 espacios.
- Líneas de hasta 100 caracteres.
- Comentarios en español (el proyecto es en español), identificadores en inglés.

## Tests

El harness es propio (`tests/test_harness.hpp`), sin GoogleTest. Motivo: cero dependencias
externas para poder compilar el proyecto en cualquier máquina.

```cpp
NEXUS_TEST(mi_test) {
    CHECK(condicion);
    CHECK_EQ(a, b);
    CHECK_NEAR(a, b, 1e-9);
}
```

Cada test debe verificar **comportamiento**, no implementación. Si refactorizas y el test
rompe sin que cambie el comportamiento, el test está mal escrito.

## Qué NO hacer

- No añadir un LLM "para mejorar el lenguaje". Rompe el principio del proyecto.
- No añadir dependencias al núcleo (nlohmann/json, fmt, etc.). Si hace falta, va en
  `infrastructure/` con un fallback.
- No silenciar contradicciones. Si el sistema se contradice, hay que reportarlo, no ocultarlo.
- No subir la confianza por defecto. El techo de Laplace existe por una razón.
