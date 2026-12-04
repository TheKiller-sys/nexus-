# Referencia de subsistemas

## infrastructure/

| Archivo | Responsabilidad |
|---------|-----------------|
| `error.hpp` | Jerarquía de excepciones con código y subsistema |
| `log.hpp/cpp` | Logger thread-safe con buffer circular de 4096 registros |
| `config.hpp/cpp` | Configuración tipada con secciones `[nombre]` |
| `ids.hpp/cpp` | IDs fuertemente tipados y generador global monótono |
| `clock.hpp/cpp` | `now_ms`, `now_steady_ns`, `ScopedTimer` |

## core/

| Archivo | Responsabilidad |
|---------|-----------------|
| `types.hpp/cpp` | `Provenance`, `Confidence`, `CognitiveState`, `ExecutionContext` |
| `nexus.hpp/cpp` | Orquestador: `learn`, `respond`, `discover`, `predict`, `evolve`, `health`, `save`, `load` |

## cognitive_atoms/

| Archivo | Responsabilidad |
|---------|-----------------|
| `concept.hpp/cpp` | `Concept`: id, nombre, tipo, features dispersas, confianza, procedencia |
| `relation.hpp/cpp` | `Relation`: arista tipada y dirigida entre conceptos |
| `hypothesis.hpp/cpp` | `Hypothesis`: proposición en evaluación, con score |
| `evidence.hpp/cpp` | `Evidence`: soporte o refutación con polaridad y fuerza |
| `atom_store.hpp/cpp` | Almacén central con índices, BFS, detección de contradicciones |

`AtomStore` mantiene tres índices: `canonicalIndex_` (nombre normalizado → id),
`outIndex_` (concepto → aristas salientes), `inIndex_` (concepto → aristas entrantes).

## semantic_engine/

| Archivo | Responsabilidad |
|---------|-----------------|
| `tokenizer.hpp/cpp` | Tokenización UTF-8 sin dependencias, división de frases |
| `lexicon.hpp/cpp` | Léxico por reglas: clase cerrada explícita, POS por sufijo |
| `parser.hpp/cpp` | Parser de dependencias superficiales (sujeto/verbo/objeto) |
| `entity_extractor.hpp/cpp` | Extracción de menciones por capitalización y POS |
| `intent_classifier.hpp/cpp` | 11 intenciones por marcadores de superficie |
| `semantic_engine.hpp/cpp` | Pipeline completo → `SemanticFrame` |

El parser no es estadístico. Es determinista, inspeccionable y depurable. Para una arquitectura
cognitiva eso importa más que la precisión bruta.

## memory_engine/

| Archivo | Responsabilidad |
|---------|-----------------|
| `episodic_memory.hpp/cpp` | Episodios con decaimiento exponencial y refuerzo |
| `semantic_memory.hpp/cpp` | Recuperación por propagación de activación y similitud |
| `procedural_memory.hpp/cpp` | Procedimientos con tasa de éxito empírica |
| `associative_memory.hpp/cpp` | Matriz de co-ocurrencia con decaimiento |
| `predictive_memory.hpp/cpp` | Historial de predicciones y calibración |
| `memory_engine.hpp/cpp` | Fachada unificada + serialización |

Decaimiento episódico: `activation * 0.5^(horas/vida_media) * (1 + 0.25 * recalls)`.
Los recuerdos recordados decaen más lento. Es la curva de Ebbinghaus aplicada.

## reasoning_engine/

| Archivo | Modo | Qué hace |
|---------|------|----------|
| `deductive.hpp/cpp` | Deductivo | Transitividad `is_a`, modus ponens, materialización |
| `inductive.hpp/cpp` | Inductivo | Generalización de propiedades por soporte |
| `abductive.hpp/cpp` | Abductivo | Inferencia a la mejor explicación |
| `analogical.hpp/cpp` | Analógico | Mapeo estructural y transferencia de relaciones |
| `causal.hpp/cpp` | Causal | Cadenas causa-efecto, intervención, ciclos |
| `probabilistic.hpp/cpp` | Probabilístico | Bayes con priors de confianza, naive Bayes en log-odds |
| `reasoning_engine.hpp/cpp` | Fachada | Ejecuta, fusiona, poda y verifica consistencia |

La fusión (`dedupe`) premia el acuerdo entre modos: si dos modos concluyen lo mismo, la
confianza sube.

## prediction_engine/

Identifica variables, proyecta cadenas causales, construye tres escenarios (base, negación,
parcial) y agrega probabilidad ponderada por `1 - incertidumbre`.

La incertidumbre combina desviación típica de las confianzas y penalización por muestra pequeña.

## discovery_engine/

- **Recombinación** — fusiona dos conceptos heredando relaciones compatibles; calcula
  coherencia (similitud) y novedad (inverso de similitud).
- **Patrones** — agrupa por `(tipo_relación, destino)` y detecta grupos con soporte ≥ 3.
- **Hipótesis** — convierte patrones y analogías en proposiciones verificables.
- **Asociaciones ocultas** — pares a distancia 2-3 sin arista directa.

## decision_engine/

Utilidad = `valor_esperado * confianza − riesgo * aversión − coste * 0.3`.

Marca `needs_review` si el margen sobre la segunda alternativa es < 0.1 o si la confianza
está por debajo del umbral configurado.

## intuitive_core/

Cuatro canales: reconocimiento (similitud de features), asociación (matriz de co-ocurrencia),
transferencia (analogía estructural), generación de posibilidades (dos saltos).

**La confianza está topada en 0.6 por diseño.** Una intuición nunca es una conclusión.

## analytical_core/

Verifica cada intuición en tres pasos:

1. **Contradicción** — oposición directa o tipos incompatibles → rechazo inmediato.
2. **Soporte** — aristas existentes, superclase compartida, camino causal.
3. **Veredicto** — `Accepted` (neto ≥ 0.4), `Weakened` (> 0.05), `Rejected`, `Undecidable`.

## cognitive_synthesis/

Coordina el ciclo completo. Agrega confianza ponderando veredictos (aceptado 1.0, debilitado
0.6, rechazado 0.0, indecidible 0.2) junto con las inferencias.

## cognitive_evolution/

- **Acquire** — refuerza conceptos al ser mencionados.
- **Revise** — error pesa el doble que acierto.
- **Consolidate** — fusiona duplicados, decae asociaciones.
- **Degrading** — detecta caída de confianza media > 20 % o > 50 contradicciones.
- **Strategies** — aprende qué modo funciona para qué tipo de problema.

## self_organizing_cognition/

Clasifica el problema (por texto o por forma del grafo), planifica la ruta, ejecuta, y si el
ciclo es débil, reorganiza ampliando modos y presupuesto.

## language_engine/

`LanguageGenerator` verbaliza `Thought`. Expresa incertidumbre con hedges calibrados
("estoy seguro de que", "diría que", "quizá", "no lo sé"). `LanguageEngine` mantiene foco
conversacional y resuelve pronombres por recencia.
