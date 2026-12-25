# NEXUS Alpha

Motor cognitivo simbólico en C++20. Sin dependencias externas. Sin LLM. Trazabilidad completa de cada conclusión.

## Qué es

Nexus es un sistema de cognición simbólica que:

- Aprende conceptos, relaciones y reglas desde texto.
- Razona con seis mecanismos coordinados (deductivo, inductivo, abductivo, analógico, causal, probabilístico).
- Induce invariantes y valida transferencias entre dominios.
- Distingue lo que sabe (`Demonstrated`) de lo que infiere (`Inferred`) y de lo que solo hipotetiza (`Hypothetical`).
- Se abstiene de afirmar cuando no tiene evidencia.
- Persiste todo su estado con checksum y verifica el round-trip.
- Expone sus capacidades por CLI, HTTP y librería.

**Lo que no es:** no es un LLM, no compite con uno en generación de lenguaje, no tiene conocimiento del mundo previo al que se le enseña.

## Arquitectura

Grafo de 15 bibliotecas estáticas con dependencias acíclicas:

```
infrastructure
  └─ cognitive_atoms
       ├─ semantic_engine
       ├─ memory_engine
       ├─ reasoning_engine (generalization, composition, retrieval, decomposition)
       ├─ prediction_engine
       ├─ discovery_engine
       ├─ decision_engine
       ├─ intuitive_core
       ├─ analytical_core
       ├─ cognitive_synthesis
       ├─ cognitive_evolution
       ├─ self_organizing
       ├─ language_engine
       ├─ system_model
       └─ domain_knowledge (emit, grammar, semantic_programming, ...)
            └─ core (Nexus facade)
                 └─ evaluation
                      └─ interfaces (cli, server, eval)
```

## Compilar

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Requiere CMake ≥ 3.20 y un compilador C++20 (GCC 11+, Clang 14+, MSVC 19.30+).

## Ejecutar tests

```bash
./build/tests/nexus_tests.exe
```

**Estado actual:** 345 tests, 0 fallidos.

## Ejecutar benchmarks

```bash
./build/nexus_eval.exe generalization
./build/nexus_eval.exe synthesis
./build/nexus_eval.exe baseline
./build/nexus_eval.exe code
./build/nexus_eval.exe false_positive
```

Los informes se escriben en `evaluation/report_*.json`.

**Estado actual del verificador principal:**

| Batería | Verificador | Resultado |
|---|---|---|
| `generalization` | `PertinenceVerifier` (sujeto+predicado ligados) | 7/8 (87.5%) |
| `synthesis` | Compilación real (`emit::verify`) | 5/5 |
| `code` | Compilación real | 6/6 |
| `baseline` | `contains` (presencia de término) | 20/20 |
| `false_positive` | `contains` | 6/6 |

Los dos fallos de `generalization` están documentados en `documentation/limitations.md` §13.

## Sustrato neuronal (sub-simbólico)

Nexus tiene ahora una capa conexionista debajo del grafo simbólico: el
`NeuralSubstrate` (`neural/`). Cada concepto se representa por un hipervector
bipolar de 1024 dimensiones (arquitectura Vector Symbolic / HDC) y sobre esa
representación operan tres mecanismos:

- **Generalización**: `bundle` de miembros → prototipo; `neighbours` recupera
  los conceptos más cercanos por similitud, sin necesidad de una arista.
- **Analogía**: `bind`/`unbind` resuelven `a:b :: c:?` (producto elemento a
  elemento, autoinverso).
- **Contextualización**: ventana de foco con decaimiento (`context_vector`,
  `predict_next`) alimentada con cada turno de `learn`/`respond`.

El aprendizaje es hebbiano: los conceptos que co-ocurren refuerzan su
asociación (saturada en [0,1]) y las transiciones se cuentan al vuelo. Nada de
gradientes ni modelo externo; todo el estado serializa a texto y se persiste.

Cuando el grafo no tiene evidencia, el sustrato añade una **pista** demarcada
("lo más parecido que conozco es X (similitud s)") sin elevar la confianza ni
cambiar el estado epistémico (sigue siendo `Unknown`).

## Persistencia en SQLite

`storage/SqliteStore` usa la amalgamation oficial de SQLite (vendorizada en
`vendor/sqlite3/`, sin dependencias externas). Esquema relacional (`concepts`,
`relations`, `rules`, `events`, `web_documents`) más un blob de estado exacto y
otro neuronal. La versión de esquema se marca con `PRAGMA user_version`.

```bash
./build/nexus_cli.exe sqlite-save data/nexus.db
./build/nexus_cli.exe sqlite-load data/nexus.db
./build/nexus_cli.exe sqlite-info data/nexus.db
```

## Adquisición web

`acquisition/` baja páginas con la pila del sistema (WinHTTP en Windows),
extrae texto (`html_to_text` + `extract_sentences`), deduplica por hash de
contenido en SQLite y enseña cada frase con `Nexus::learn`.

```bash
./build/nexus_cli.exe web-learn "https://example.com/"     # un ciclo
./build/nexus_cli.exe web-loop "https://a.org,https://b.org"  # cada N minutos
```

Configurable en `configuration/nexus.conf` (`[web] enabled, sources,
interval_minutes, max_sentences_per_document`).

## API HTTP

Arrancar el servidor:

```bash
./build/nexus_server.exe 8765
```

Endpoints versionados (`/v1/`):

| Método | Ruta | Cuerpo | Respuesta |
|---|---|---|---|
| GET | `/v1/health` | — | `{status, version, concepts, relations, hypotheses, contradictions, rules, turns}` |
| GET | `/v1/state` | — | idem |
| GET | `/v1/generalize` | — | `{invariants: [{kind, support, confidence, pattern}]}` |
| GET | `/v1/contradictions` | — | `{count, items: [{previous, incoming, resolution, description}]}` |
| POST | `/v1/learn` | `{text}` | `{understood, ambiguity, note, concepts, relations}` |
| POST | `/v1/reason` | `{query}` | `{reply, epistemic, confidence, uncertainty, elapsedMs, concepts}` |
| POST | `/v1/chat` | `{text, mode}` | según `mode` (`learn` o `respond`) |
| POST | `/v1/transfer` | `{source, target}` | los 7 campos del `TransferResult` |
| POST | `/v1/synthesize` | `{intent, language}` | `{ok, language, code, reason}` |
| POST | `/v1/teach-sense` | `{word, sense, context?}` | `{ok, word, sense}` |
| POST | `/v1/save` | — | `{ok}` |

Aliases sin versión (`/health`, `/state`, `/chat`) se mantienen para compatibilidad.

Errores: `{error: {code, message}}` con status HTTP correcto (400/404/405).

## Persistencia

```bash
# Guardar el estado (el servidor lo hace automáticamente al cerrar)
./build/nexus_cli.exe save

# Cargar
./build/nexus_cli.exe load
```

Formato binario con checksum FNV-1a. `load()` rechaza estados corruptos. Retrocompatible con saves V1 (sin `sense_id`).

## Estructura del repositorio

```
core/               Fachada Nexus (god object deliberado)
cognitive_atoms/    Concept, Relation, Rule, Hypothesis, Evidence, AtomStore
semantic_engine/    Lexicon, Parser, IntentClassifier, SemanticEngine
memory_engine/      Episodic, Semantic, Procedural, Associative, Predictive
reasoning_engine/   Los 6 motores + generalization + composition + retrieval
prediction_engine/  Predicción con incertidumbre explícita
discovery_engine/   Patrones, hipótesis, asociaciones ocultas
decision_engine/    Decisión con margen y caveats
intuitive_core/     Intuición por analogía
analytical_core/    Verificación con soporte/oposición
cognitive_synthesis/  Integración de memoria + intuición + análisis + razonamiento
cognitive_evolution/  Refuerzo, revisión, consolidación
self_organizing/    Planificación de ruta cognitiva
language_engine/    Generación de lenguaje desde Thought
system_model/       Modelo de proyecto + razonamiento de ingeniería
domain_knowledge/   Emisores (Python/JS/C++), gramáticas, IR, síntesis
evaluation/         Baterías + verificadores (syntax, projection, semantic, pertinence)
interfaces/         CLI, servidor HTTP, evaluador
tests/              335 tests (unitarios + integración + capacidades)
documentation/      Arquitectura, decisiones, limitaciones
```

## Documentación

- `documentation/limitations.md` — qué no hace y por qué (honesto, actualizado).
- `documentation/subsystems.md` — descripción de cada subsistema.
- `documentation/decisions.md` — ADRs (decisiones arquitectónicas).
- `documentation/architecture.md` — visión general.

## Estado de las fases de mejora

Ejecutadas y verificadas:

- **Fase 1** — Verificadores semánticos + `PertinenceVerifier`. `generalization` pasó de falso 100% a 87.5% real.
- **Fase 2** — `solve()` unificado con `solve_with_context()`; falla limpio sin roles.
- **Fase 3** — Aprendizaje léxico (`learn_word`, `learn_unresolved`, persistencia).
- **Fase 4** — Separación de sentidos (`sense_id`, `teach_sense`, índice `canonical#sense`).
- **Fase 5** — Encapsulación: `atoms()` es const; `atoms_mutable()` para usos internos.
- **Fase 6** — API versionada `/v1/*` con endpoints para generalización, transferencia, síntesis, sentidos, contradicciones.
- **Fase 7** — Documentación sincronizada (este README + `limitations.md` actualizado).
- **Fase 8** — Pruebas A-G de capacidad cognitiva real (`probe_a_*` … `probe_i_*`).
- **Fase 9** — Materialización de transferencias (`transfer_structural`, `materialize_transfer`).
- **Fase 10** — Propagación de contradicciones al razonamiento (`ReasoningResult::disputed`).
- **A1** — Sintagmas nominales copulativos (`ser vivo` como concepto compuesto). `g03` pasa.
- **B1/B2** — Auditoría de huérfanos y conexión: bucle predictivo cerrado, descubrimiento en
  `learn()` cada 8 llamadas, evolución ya conectada.

## Filosofía

El sistema está diseñado para **declarar ignorancia antes que inventar estructura**. Cada conclusión lleva su procedencia y su nivel de confianza. Cada regla puede ser refutada por contraejemplos. Cada transferencia requiere validación estructural antes de aplicarse.

Eso lo hace menos fluido que un LLM. También lo hace auditable.

## Licencia

Ver `LICENSE` si existe. Proyecto en desarrollo.
