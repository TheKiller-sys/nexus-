# Registro de decisiones arquitectónicas (ADR)

Formato: cada decisión con contexto, opciones consideradas, decisión y consecuencias.

---

## ADR-001 — C++ como núcleo, Python como periferia

**Contexto.** El plan pedía C++ para el núcleo cognitivo y Python para experimentación.

**Opciones.**
1. Todo en Python. Rápido de escribir, lento en ejecución, difícil de tipar.
2. Todo en C++. Rápido, verboso, difícil de iterar.
3. C++ núcleo + Python bindings. Lo mejor de ambos, coste de mantener dos capas.

**Decisión.** Opción 3.

**Consecuencias.**
- El núcleo es `nexus_core` (C++20), sin dependencias externas.
- Los bindings son opcionales (`-DNEXUS_BUILD_PYTHON=ON`).
- `python/nexus_client.py` funciona con o sin el módulo nativo, delegando en el CLI si falta.
- Coste: hay que mantener la API sincronizada en dos sitios.

---

## ADR-002 — Sin LLM, sin embeddings, sin gradiente

**Contexto.** El objetivo es una arquitectura cognitiva propia, no un wrapper de un modelo.

**Opciones.**
1. Usar un LLM para el lenguaje y el grafo para el razonamiento. Rápido, pero el pensamiento
   ocurriría en el LLM.
2. Entrenar embeddings propios. Requiere corpus masivo y GPU.
3. Representación simbólica con features dispersas construidas en vivo.

**Decisión.** Opción 3.

**Consecuencias.**
- El sistema no sabe hablar de propósito general. Sabe razonar sobre lo que se le enseña.
- Cada concepto es inspeccionable: puedes ver sus features, su confianza, su procedencia.
- La similitud funciona desde el primer concepto, sin entrenamiento.
- Coste: el vocabulario es limitado y el parser es de reglas.

---

## ADR-003 — Parser de dependencias superficiales, no estadístico

**Contexto.** Se necesita extraer estructura de frases sin dependencias externas.

**Opciones.**
1. Integrar spaCy/Stanza vía Python. Rompe el principio de núcleo autocontenido.
2. Parser de constituyentes completo (CYK/Earley). Correcto pero lento y complejo.
3. Parser de dependencias por reglas heurísticas: encontrar verbo raíz, sujeto, objeto.

**Decisión.** Opción 3.

**Consecuencias.**
- Funciona para frases simples y declarativas.
- Falla con subordinadas, coordinaciones complejas y orden no canónico.
- Es determinista, inspeccionable y depurable — lo que una arquitectura cognitiva necesita.
- Coste: la comprensión de texto real es limitada.

---

## ADR-004 — Confianza con suavizado de Laplace

**Contexto.** Toda creencia necesita un valor de confianza que se actualice con evidencia.

**Opciones.**
1. Frecuencia simple: `positivos / total`. Falla con 1/1 → certeza absoluta.
2. Probabilidad bayesiana completa con priors por concepto. Correcto pero requiere priors
   bien calibrados que no tenemos.
3. Laplace: `(positivos + 1) / (total + 2)`. Nunca llega a 0 ni a 1.

**Decisión.** Opción 3, con `mass` separada para trackear cuánta evidencia hay.

**Consecuencias.**
- Ninguna cantidad finita de evidencia produce certeza. El sistema siempre puede aprender.
- `mass` permite distinguir "confianza alta con poca evidencia" de "confianza alta con mucha".
- Coste: el sistema es permanentemente humilde, incluso cuando debería estar seguro.

---

## ADR-005 — Asimetría del error en revisión de creencias

**Contexto.** Cuando una predicción falla, ¿cuánto debe bajar la confianza?

**Opciones.**
1. Simétrico: acierto y error pesan igual.
2. Asimétrico 2:1: el error pesa el doble.
3. Asimétrico agresivo: el error invalida la creencia.

**Decisión.** Opción 2.

**Consecuencias.**
- Una refutación sólida vale más que varias confirmaciones, porque las confirmaciones pueden
  ser coincidencia.
- Una creencia errónea se corrige en pocos ciclos sin colapsar por un solo fallo.
- Coste: el sistema tarda en recuperar confianza tras un error.

---

## ADR-006 — Intuición con techo de confianza en 0.6

**Contexto.** El núcleo intuitivo propone candidatos rápidamente, sin verificar.

**Opciones.**
1. Confianza libre según la fuerza de la señal. Riesgo: una asociación fuerte parece conclusión.
2. Techo fijo en 0.6. La intuición nunca puede ser conclusión por sí sola.

**Decisión.** Opción 2.

**Consecuencias.**
- `IntuitiveCore` no puede producir un `Thought` con confianza alta sin pasar por el analítico.
- El diseño obliga a la verificación: es imposible saltarse el núcleo analítico.
- Coste: el sistema es más lento que si confiara en la intuición.

---

## ADR-007 — `Undecidable` como estado de primera clase

**Contexto.** ¿Qué hace el sistema cuando no tiene conocimiento suficiente?

**Opciones.**
1. Devolver la mejor conjetura con confianza baja. Riesgo: parece que sabe.
2. Devolver vacío. Riesgo: el usuario no sabe qué falta.
3. Estado `Undecidable` explícito con lista de conocimiento requerido.

**Decisión.** Opción 3.

**Consecuencias.**
- El sistema dice exactamente qué necesitaría saber para responder.
- `Verdict::requiredKnowledge` se rellena con los conceptos implicados.
- Coste: más código y más estados que gestionar.

---

## ADR-008 — Persistencia en texto plano, no SQLite

**Contexto.** El plan pedía SQLite para almacenamiento persistente.

**Opciones.**
1. SQLite desde el principio. Requiere dependencia y esquema.
2. Texto plano con formato propio. Sin dependencias, legible, diffeable.

**Decisión.** Opción 2 por ahora, SQLite en el roadmap.

**Consecuencias.**
- `Nexus::save()` produce un archivo legible y versionable.
- Cargar 10 000 conceptos tarda más que con SQLite, pero es aceptable.
- Coste: no hay consultas, ni índices, ni transacciones. Para grafos grandes habrá que migrar.

---

## ADR-009 — Harness de tests propio en lugar de GoogleTest

**Contexto.** El plan pedía GoogleTest.

**Opciones.**
1. GoogleTest. Estándar, potente, requiere descarga y build.
2. Harness propio de 100 líneas. Cero dependencias, suficiente para unit tests.

**Decisión.** Opción 2.

**Consecuencias.**
- El proyecto compila en cualquier máquina con CMake y un compilador, sin red.
- `NEXUS_TEST`, `CHECK`, `CHECK_EQ`, `CHECK_NEAR` cubren el 95 % de los casos.
- Coste: sin fixtures, sin mocking, sin parametrización. Si el proyecto crece, habrá que migrar.

---

## ADR-010 — Rutas cognitivas adaptativas por tipo de problema

**Contexto.** ¿Se ejecuta siempre el mismo pipeline o se adapta al problema?

**Opciones.**
1. Pipeline fijo. Simple, predecible, derrochador.
2. Todas las combinaciones posibles. Explosión combinatoria.
3. Siete rutas predefinidas según el tipo de problema.

**Decisión.** Opción 3.

**Consecuencias.**
- Verificar desactiva la intuición: un hunch no es evidencia.
- Descubrir amplía el presupuesto y activa el motor de descubrimiento.
- El presupuesto varía de 1.5 s (definición) a 10 s (descubrimiento).
- Coste: la clasificación del problema puede equivocarse. Mitigación: `reorganize()` reintenta
  con ruta ampliada si el ciclo fue débil.
