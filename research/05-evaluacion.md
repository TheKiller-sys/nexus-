# 05 — Evaluación: el hueco bloqueante

## Problema

`evaluation/` está vacío. No hay benchmarks, ni métricas, ni comparación contra líneas base.

Sin esto, cualquier afirmación sobre el sistema ("razona bien", "aprende", "detecta
contradicciones") es una impresión, no un dato.

**Este es el hueco más grave del proyecto.** Más que la falta de concurrencia o de LSH: un
sistema sin evaluación no se puede mejorar, porque no se sabe si un cambio mejora o empeora.

## Qué medir

### 1. Comprensión

Dado un conjunto de frases con estructura conocida, ¿extrae el `SemanticFrame` correcto?

Métrica: precisión/recall de (agente, predicado, paciente) contra anotación manual.

Corpus mínimo: 50 frases cubriendo:
- Declarativas simples.
- Definiciones ("X es un Y").
- Negaciones.
- Preguntas causales.
- Preguntas de definición.
- Coordinaciones simples.
- Subordinadas (donde fallará — eso es el dato).

### 2. Razonamiento deductivo

Dado un grafo construido a mano con cadenas `is_a` conocidas, ¿deriva todas las conclusiones
válidas y ninguna inválida?

Métrica: precisión y recall de la clausura transitiva.

### 3. Detección de contradicciones

Grafos con contradicciones inyectadas. ¿Las encuentra todas? ¿Genera falsos positivos?

Métrica: precisión, recall, F1.

### 4. Memoria

Dado un conjunto de experiencias, ¿recupera las relevantes para una consulta?

Métrica: precision@k, recall@k.

### 5. Calibración

Tras N predicciones resueltas, ¿el error de calibración baja?

Métrica: Brier score, curvas de fiabilidad.

### 6. Latencia

P50, P95, P99 del ciclo cognitivo completo en función del tamaño del grafo.

Métrica: ms por consulta vs número de conceptos.

## Estructura propuesta

```
evaluation/
  corpora/
    sentences.jsonl       # frases con anotación
    graphs/               # grafos de prueba en formato NEXUS_STATE_V1
    contradictions.jsonl  # grafos con contradicciones conocidas
  benchmarks/
    comprehension.cpp
    deduction.cpp
    contradiction.cpp
    memory.cpp
    calibration.cpp
    latency.cpp
  runner.cpp              # ejecuta todos, produce informe
  reports/                # salida (gitignored)
```

## Formato de salida

```
== Evaluación NEXUS Alpha ==

Comprensión
  frases: 50
  precisión agente:    0.82
  precisión predicado: 0.91
  precisión paciente:  0.74
  recall global:       0.79

Deducción
  cadenas: 120
  precision: 1.00
  recall:    0.94

Contradicciones
  inyectadas: 40
  detectadas: 37
  falsos positivos: 2
  F1: 0.95

Latencia (1000 conceptos)
  P50: 12 ms
  P95: 34 ms
  P99: 61 ms
```

## Qué la invalidaría

Nada. La evaluación es siempre necesaria. Lo que puede cambiar es qué se mide.

## Prioridad

**Bloqueante.** Antes de añadir cualquier feature nueva (LSH, concurrencia, vocabulario), hace
falta la línea base. Sin ella, no se puede saber si las mejoras son mejoras.

## Primer paso concreto

Empezar por el benchmark de deducción: es el más fácil de construir (grafos sintéticos con
verdad conocida) y el más informativo (mide el núcleo del razonamiento).

```cpp
// benchmarks/deduction.cpp — esbozo
for (int depth = 1; depth <= 10; ++depth) {
    AtomStore store;
    // cadena de depth conceptos: c0 is_a c1 is_a ... is_a cN
    for (int i = 0; i < depth; ++i) { /* crear arista */ }

    DeductiveReasoner reasoner(store);
    auto chain = reasoner.classify(c0, depth + 2);

    // Esperado: depth pasos. Verificar.
    assert(chain.steps.size() == depth);
}
```

Eso son 30 líneas y ya dice algo real sobre el sistema.
