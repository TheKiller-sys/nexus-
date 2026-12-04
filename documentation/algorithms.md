# Algoritmos de NEXUS Alpha

Este documento explica *por qué* cada algoritmo es como es. El código dice qué hace; esto dice
qué se descartó y por qué.

## 1. Similitud de conceptos: coseno sobre features dispersas

```cpp
double Concept::similarity(const Concept& other) const;
```

Cada concepto lleva un vector disperso de features (`"animal" → 1.0`, `"mascota" → 0.8`).
La similitud es el coseno entre esos vectores.

**Por qué no embeddings.** Los embeddings requieren entrenamiento sobre corpus masivo. NEXUS
aprende de lo que se le dice, en vivo. Las features se construyen desde el léxico, el tipo y
las relaciones observadas — sin gradiente.

**Por qué no Jaccard sola.** Jaccard ignora los pesos. `key_overlap()` existe como criba
rápida (O(k)), pero la decisión final usa coseno.

**Limitación conocida.** Dos conceptos con features vacías son similares solo si comparten
canónico exacto. Un concepto nuevo sin features es invisible a la similitud hasta que se le
asocia algo.

## 2. Deduplicación: canónico primero, similitud después

`AtomStore::add_or_merge()`:

1. Busca por forma canónica. Si existe → fusiona features y refuerza confianza.
2. Si no, compara contra todos los conceptos del mismo tipo con similitud ≥ umbral (0.92).

**Por qué el canónico primero.** Es O(1) y resuelve el 95 % de los casos reales
("Perro" vs "perro" vs "ÁRBOL" vs "arbol").

**Por qué el paso 2 es O(n²).** Es caro y lo sabemos. `detect_duplicates()` también es O(n²).
Para 200 000 conceptos eso es inviable. La mitigación actual: solo compara mismo tipo, y solo
si ambos tienen features. La solución real requiere LSH o un índice de similitud — pendiente.

## 3. Propagación de activación

```cpp
std::vector<SemanticHit> SemanticMemory::spread_activation(seeds, maxDepth, limit);
```

BFS desde las semillas. Energía inicial 1.0, se propaga como `energía * 0.6 * peso_arista`.
Se corta por debajo de 0.05.

**Por qué 0.6.** Con 0.6, tres saltos dan 0.216 — suficiente para ser relevante. Con 0.5,
tres saltos dan 0.125 — demasiado ruido. Con 0.8, el grafo entero se activa. 0.6 es el punto
donde la propagación sigue siendo local.

**Por qué BFS y no PageRank.** PageRank da importancia global. Aquí queremos relevancia
*contextual*: qué está cerca de esta consulta concreta. BFS con decaimiento hace eso.

## 4. Confianza: Laplace con asimetría del error

```cpp
Confidence::from_evidence(positivos, negativos) {
    value = (positivos + 1) / (positivos + negativos + 2);
}
```

Suavizado de Laplace. Con 0 evidencia → 0.5. Con 10 positivos y 0 negativos → 0.917, nunca 1.0.

**Por qué nunca 1.0.** Un sistema que cree al 100 % deja de buscar evidencia. El techo
implícito es `(n+1)/(n+2)`, que tiende a 1 pero no llega.

**Asimetría del error.** En `CognitiveEvolution::revise()`, un fallo se registra como
`revised_with(0, observed * 2.0)`. Doble peso. Es la asimetría estándar en revisión de
creencias: una refutación sólida vale más que diez confirmaciones, porque las confirmaciones
pueden ser coincidencia.

## 5. Razonamiento deductivo: transitividad con control de ciclos

```cpp
ReasoningChain DeductiveReasoner::classify(ConceptId subject, maxDepth);
```

BFS sobre aristas `is_a`. Cada paso hereda la confianza de la arista. La confianza de la
cadena se agrega como:

```
confianza = (∏ confianzas)^(1/√n)
```

**Por qué esa fórmula.** Producto puro haría que una cadena de 10 pasos al 0.9 diera 0.35 —
injustamente bajo. La raíz de `n` suaviza: 10 pasos al 0.9 dan 0.76. Sigue penalizando la
longitud, pero no la castiga exponencialmente.

**Control de ciclos.** `visited` por BFS. Un `is_a` circular es un error de datos, no una
inferencia válida. `detect_contradictions()` lo reporta explícitamente.

## 6. Razonamiento analógico: firma estructural

```cpp
double AnalogicalReasoner::structural_signature(ConceptId id);
```

Entropía de Shannon de la distribución de tipos de relación salientes.

Un concepto con 3 `is_a` y 0 de lo demás tiene entropía 0. Uno con 2 `is_a`, 2 `has_a`,
2 `cause` tiene entropía ~1.58. Dos conceptos con entropía parecida tienen "forma" parecida.

**Por qué entropía y no grado.** El grado solo cuenta cantidad. La entropía captura
*diversidad estructural*: un nodo con 10 aristas del mismo tipo es distinto de uno con 10
aristas de 5 tipos.

**Bonus por distancia.** Las analogías entre vecinos son triviales. `find_analogies()` suma
0.15 a conceptos que no están a distancia ≤ 2. Una analogía entre regiones lejanas del grafo
es informativa; entre hermanos, no.

**Por qué no se transfiere `is_a`.** Si A es un perro y B se parece a A, B *no* es
automáticamente un perro. Transferir identidad taxonómica por analogía es un error clásico.
El código lo excluye explícitamente.

## 7. Abducción: cobertura penalizada

```cpp
Inference AbductiveReasoner::best_explanation(observations, limit);
```

Cada causa candidata acumula la confianza de las explicaciones que da. La confianza final es:

```
confianza = (suma_confianzas / n_explicadas) * cobertura
```

**Por qué penalizar cobertura alta.** Una causa que "explica todo" es sospechosa — es el
problema del overfitting en inferencia abductiva. Multiplicar por cobertura evita que una
causa genérica gane siempre.

## 8. Probabilístico: Bayes con damping

```cpp
double ProbabilisticReasoner::combine_evidence(hypothesis, evidence);
```

Naive Bayes en espacio log-odds:

```
log_odds = log(p/(1-p)) + Σ log(l/(1-l)) * 0.5
```

**Por qué 0.5.** Las evidencias en un grafo no son independientes: si E1 y E2 apuntan a H,
probablemente comparten causa. El damping de 0.5 corrige parcialmente la violación del supuesto
naive Bayes. No la elimina — es una aproximación honesta.

**Prior desde confianza.** `prior = 0.2 * conf + 0.8 * conf * mass_factor`. Un concepto con
confianza alta pero masa baja tiene prior moderado. Sin masa, la confianza es una suposición.

## 9. Decaimiento episódico

```cpp
double Episode::decayed_activation(halfLifeHours) const {
    return activation * pow(0.5, horas / halfLife) * (1 + 0.25 * recalls);
}
```

Curva de Ebbinghaus con refuerzo por recuperación. Cada `recall` incrementa `recalls`, lo que
extiende la vida efectiva del recuerdo.

**Por qué refuerzo multiplicativo.** Un recuerdo recordado 4 veces decae al doble de velocidad
efectiva. Es lo que hace que las experiencias repetidas se consoliden y las únicas se pierdan.

## 10. Descubrimiento: novedad vs coherencia

```cpp
Combination DiscoveryEngine::recombine(ConceptId a, ConceptId b);
```

- `coherencia = similitud(a,b) + bonus_mismo_tipo`
- `novedad = (1 - similitud) * 0.8 + 0.1`

**El trade-off explícito.** Combinar cosas similares es coherente pero obvio. Combinar cosas
distantes es novedoso pero probablemente absurdo. El sistema reporta ambas métricas en vez de
colapsarlas en un solo número, para que el consumidor decida.

`hidden_associations()` usa el producto `novedad * coherencia` como ranking — el punto dulce.

## 11. Decisión: utilidad multi-criterio

```
utilidad = valor_esperado * confianza − riesgo * aversión − coste * 0.3
```

`aversión` es configurable (`decision.risk_aversion`, default 0.5). Subirla hace al sistema
conservador; bajarla, arriesgado.

**Margen de fragilidad.** Si la diferencia con la segunda alternativa es < 0.1, se marca
`needs_review`. Una decisión que gana por poco no es una decisión: es una moneda al aire.

## 12. Clasificación de problemas

`SelfOrganizingCognition::classify()` usa dos señales:

1. **Marcadores textuales** ("por qué" → Explanation, "verifica" → Verification).
2. **Forma del grafo** cuando no hay texto: un concepto con más `is_a` que `cause` es un
   problema de clasificación; con `cause` presentes, de explicación.

**Por qué heurísticas y no un clasificador entrenado.** No hay datos de entrenamiento. Un
clasificador entrenado con 50 ejemplos sería peor que estas reglas y mucho menos depurable.

## 13. Veredicto analítico

```
neto = soporte − oposición
Accepted    si neto ≥ 0.4
Weakened    si neto > 0.05
Undecidable si soporte < 0.05 y oposición < 0.05
Rejected    en otro caso
```

**Por qué `Undecidable` existe.** Es el estado más importante del sistema. Un motor que solo
sabe decir sí o no es peligroso. `Undecidable` además rellena `requiredKnowledge`, que dice
exactamente qué habría que aprender para poder decidir.
