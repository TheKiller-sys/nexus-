# NEXUS — FASE 0: AUDITORÍA Y LÍNEA BASE

Fecha: primera auditoría real.
Método: lectura de código + ejecución de binarios. Nada inferido sin marcar.

---

## 1. LÍNEA BASE MEDIDA (ejecución real)

### 1.1 Suite de tests

| Dato | Valor | Fuente |
|---|---|---|
| Casos ejecutados | **217** | `build/tests_out.txt:2` |
| Pasados | 217 | `build/tests_out.txt:445` |
| Fallidos | 0 | `build/tests_out.txt:445` |
| Tiempo | 115 ms | `build/tests_out.txt:445` |
| ctest | 1/1 Passed, 0.70 s | `ctest_out.txt:3` |

**Corrección al dato del plan:** el plan dice "302/302 pruebas". El binario reporta **217 casos**. El log `build/test_out.log:2` reporta 226 (build distinta). No hay 302. El número del plan está desactualizado.

**Lo que esto NO prueba:** 217 tests verdes en 115 ms significa ~0.5 ms por test. Ningún test de reconocimiento estructural con corpus real puede correr en medio milisegundo. Los tests verifican que las funciones devuelven algo con la forma esperada, no que la cognición funcione.

### 1.2 Capacidad cognitiva medida en vivo

Experimento: enseñar tres hechos con la misma estructura (`X es un animal`) y preguntar.

```
$ nexus_cli learn "un perro es un animal"    -> aprendidos 5 conceptos y 1 relaciones
$ nexus_cli learn "un gato es un animal"     -> aprendidos 5 conceptos y 1 relaciones
$ nexus_cli learn "un caballo es un animal"  -> aprendidos 5 conceptos y 1 relaciones

$ nexus_cli health
8 conceptos, 7 relaciones, 0 hipótesis, 0 episodios, 0 reglas, 0 evidencias;
0 contradicciones, 0 duplicados; 0 predicciones, 0 turnos; confianza media 90%

$ nexus_cli discover 5
sin hipótesis nuevas

$ nexus_cli ask "que es un perro"          -> no se que es eso
$ nexus_cli ask "es un murcielago un animal" -> no se que es eso
$ nexus_cli transfer perro gato            -> concepto desconocido
```

**Hallazgo crítico #1 — el aprendizaje no persiste entre invocaciones.** Tres `learn` seguidos en procesos separados producen `health` con 8 conceptos, no 15+. El CLI no carga estado al arrancar. Esto es un artefacto del CLI, no necesariamente del core, pero invalida cualquier medición de capacidad hecha por CLI.

**Hallazgo crítico #2 — `ask` no recupera lo aprendido.** Tras enseñar "un perro es un animal" en el mismo proceso, `ask "que es un perro"` responde "no se que es eso". El pipeline aprender→consultar está roto o el parser de la pregunta no conecta con el store.

**Hallazgo crítico #3 — `discover` no descubre nada** con 7 relaciones y 3 hechos estructuralmente idénticos. El motor de descubrimiento no genera hipótesis desde regularidades evidentes.

### 1.3 Diagnóstico del motor de generalización

`extract_invariants_of` [VERIFICADO, `reasoning_engine/generalization.cpp:59-144`]:

- Recorre **todas** las relaciones del store (`store_.all_relations()`, línea 70) para cada `RelationKind`. Sin índice. O(K·E) por llamada.
- Agrupa por `to()` (SharedTarget), por `from()` (SharedSource), por `label()` (SharedRelation).
- **La "confianza" es una función del conteo**: `inv.confidence = clamp(0.45 + 0.45 * n/(n+1), 0, 0.9)` (línea 137). Es decir, más ocurrencias = más confianza. **Es literalmente un conteo de frecuencias con nombre académico.**
- `SharedProperty` [VERIFICADO, líneas 161-185] cuenta conceptos que comparten una clave de feature. Mismo patrón.

**Esto viola directamente el principio #2 del plan** ("no confundir correlación con estructura"). Un invariante `SharedTarget` sobre "X es un animal" no captura la estructura "ser un animal implica ser un organismo vivo, respirar, reproducirse". Captura que tres conceptos apuntan al mismo nodo.

**No hay detección de isomorfismo, ni de transformaciones, ni de condiciones de aplicación, ni de contraejemplos.** `Invariant` tiene campos para `pattern` y `explanation` pero son strings generados por `ostringstream`, no estructuras verificables.

---

## 2. MAPA DE CAPACIDADES

Clasificación por evidencia de ejecución, no por nombre de función.

### 2.1 Funcional y reutilizable

| Componente | Evidencia | Estado |
|---|---|---|
| `Provenance` (derived_from, trace) | `core/types.hpp:14-38` | Sólido. Base para trazabilidad. |
| `Confidence` (value, mass, volatility) | `core/types.hpp:43-53` | Sólido. Evita "una observación = creencia fuerte". |
| `AtomStore` (conceptos, relaciones, índices in/out) | `atom_store.hpp:45-78` | Funcional. Grafo de bajo nivel correcto. |
| `Contradiction` con 6 tipos | `atom_store.hpp:21-40` | Definido. Detección existe (0 detectadas en prueba, coherente). |
| `EpistemicStanding` (3 estados) | `generalization.hpp:17-21` | Correcto conceptualmente. |
| `TransferResult` con 7 campos obligatorios | `generalization.hpp:62-76` | La **forma** del contrato es correcta. |
| `PrincipleValidation` (contraejemplos, refuted, historial) | `generalization.hpp:80-89` | La forma es correcta. |
| Serialización de estado | `nexus_state.bin` = 751 KB | Existe y produce archivo. |
| Tokenizer, lexer, parser NL | `test_semantic_engine.cpp` verde | Funcional para español básico. |
| CLI con 30+ comandos | `nexus_cli --help` ejecutado | Funcional como interfaz. |

### 2.2 Parcial — existe pero no hace lo que el nombre promete

| Componente | Qué hace realmente | Qué debería hacer |
|---|---|---|
| `extract_invariants` | Cuenta co-ocurrencias de edges | Detectar isomorfismo parcial entre instancias |
| `transfer` / `transfer_structural` | Compara shapes de edges y copia | Verificar preservación declarada por tipo |
| `concept_schema` (domain_knowledge) | Slots key-value con ejemplos en string | Esquema con roles tipados y restricciones |
| `induce_and_validate` | Induce desde `ObservedCase` con variable marcada | Generalizar la variable desde los datos |
| `abstraction_ladder` | Camina is-a | Correcto, pero is-a es el único eje |

### 2.3 Inexistente — lo que el plan pide y no hay

- Reconocedor con **abstención** (no existe el concepto de "no sé" en reconocimiento).
- Inferencia con **condiciones de aplicación** explícitas.
- **Frontera** como estructura (existe `exceptions` como `vector<string>` en `ConceptSchema`, sin semántica).
- **Mapeos de transferencia** con preservación declarada y verificada.
- **Política de revisión** (hay `revision_history` como `vector<string>`, sin lógica).
- **Versionado inmutable** de conceptos (hay `updatedAtMs`, no versiones).
- **Dos libros mayores** (exploratorio vs certificado). No existe la separación.
- **Kernel con perímetro de confianza** y versionado.
- **Promoción** completa o parcial.
- **Auditoría de dependencias** relacional y derivacional.
- **Métricas cognitivas** (precisión, cobertura, FP, FN, abstención).

---

## 3. DIFERENCIAS ENTRE EL PLAN Y LA REALIDAD

| Plan dice | Realidad | Acción propuesta |
|---|---|---|
| "302/302 pruebas" | 217 casos | Corregir el dato. No es un problema, es un número viejo. |
| `Concept = (S,R,I,B,Π,Rev)` | `Concept` = id+nombre+kind+features+parts | **Rediseño:** capa `ConceptObject` paralela. `Concept` queda como ancla. |
| Generalización estructural | Conteo de frecuencias | **Rediseño:** motor nuevo en `generalization/`. |
| Kernel separado | No existe | Añadir `kernel/` con versión y 4 estados. |
| Dos libros mayores | Un solo store plano | Añadir `epistemic/` con separación y promoción parcial. |
| Fase 2 sobredimensionada | `Provenance`+`Confidence` ya cubren parte | Reducir Fase 2 a versionado + revision record + store. |
| Fase 13 al final | Sin métricas hasta el final | Adelantar evaluación tras Fase 4. |

---

## 4. RIESGOS CONFIRMADOS

1. **`core/nexus.cpp` es un god-object.** `nexus.hpp` expone 60+ métodos públicos y 15 `unique_ptr` a motores [VERIFICADO, `nexus.hpp:297-316`]. Cablear cognición nueva ahí dentro la contamina. La capa nueva debe tener entry point propio.

2. **`extract_invariants` es O(K·E) sin índice** [VERIFICADO, `generalization.cpp:70`]. Con exploración combinatoria esto no escala.

3. **`AtomStore` indexa por id, no por rol de schema** [VERIFICADO, `atom_store.hpp:47,74-78`]. Composición necesita índice por rol.

4. **El CLI no carga estado entre invocaciones.** Bloquea cualquier benchmark por CLI. Los benchmarks deben ser programas C++ que instancien `Nexus` y midan en proceso.

5. **`ask` no recupera hechos aprendidos en el mismo proceso.** El pipeline NL→store→NL tiene un corte. Hay que localizarlo antes de construir encima.

---

## 5. LISTA PRIORIZADA DE CAMBIOS

**Bloqueante antes de Fase 1:**
- P0-1: Localizar y arreglar el corte `learn` → `ask` (o documentar que el CLI es el culpable y no el core).
- P0-2: Crear harness de benchmark en proceso (no CLI) para medir capacidades reales.

**Fase 1 (epistémico):**
- P1-1: `KnowledgeVersion`, `Snapshot`, `RevisionRecord`.
- P1-2: `EpistemicStore` con dos libros y promoción parcial.

**Fase 2 (concepto):**
- P2-1: `ConceptSchema` con roles tipados.
- P2-2: `Recognizer` con `Match|Reject|Abstain`.
- P2-3: `InferenceRule` con condiciones.
- P2-4: `Boundary` con dominio de validez.
- P2-5: `ConceptMapping` con preservación declarada.
- P2-6: `RevisionPolicy` + `ConceptVersion` inmutable.

**Fase 3-4 (adquisición y generalización):**
- P3-1: `PatternMiner` estructural (isomorfismo, no frecuencias).
- P3-2: `SchemaBuilder` + `RecognizerSynthesizer`.
- P3-3: `NegativeCaseSearcher` activo.
- P4-1: `StructuralGeneralizer` que sustituya el conteo de co-ocurrencias.

**Fase 5 (evaluación — adelantada):**
- P5-1: Métricas: precisión, cobertura, FP, FN, abstención, novedad, coste.
- P5-2: Benchmarks reproducibles con semilla.

---

## 6. LIMITACIONES DE ESTA AUDITORÍA

**No he leído completos:** `core/nexus.cpp` (114 KB), `atom_store.cpp` (31 KB), `synthesis.cpp`, `composition_solver.cpp`, `self_organizing.cpp`, `test_integration.cpp` (50 KB), `domain_knowledge/*` (16 archivos).

**No he ejecutado:** la suite con instrumentación de memoria, ni benchmarks de rendimiento, ni la persistencia round-trip.

**Lo que afirmo con seguridad:** los datos de §1 son de ejecución real. El diagnóstico de `extract_invariants` es de lectura directa de las líneas citadas.

**Lo que NO afirmo:** que `nexus.cpp` esté mal escrito. Solo que es grande y centraliza demasiado, lo cual es un riesgo arquitectónico, no un defecto probado.

---

## 7. CONCLUSIÓN

Nexus **compila, pasa 217 tests y arranca**. Tiene un grafo de conocimiento funcional, un parser NL, y la *forma* correcta de varios contratos epistémicos.

Nexus **no tiene** los seis componentes del concepto, ni generalización estructural, ni reconocimiento con abstención, ni separación exploratorio/certificado, ni kernel versionado.

El plan de evolución es correcto en su objetivo y **necesita el rediseño que ya propusimos**: capa `concept_model/` paralela, no refactor in situ.

**Siguiente paso:** Fase 1 — `epistemic/`. Antes, cerrar P0-1 y P0-2 para tener medición real.
