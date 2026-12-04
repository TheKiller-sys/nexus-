# 03 — Cerrar el bucle de calibración predictiva

## Problema

`PredictiveMemory` guarda predicciones con su probabilidad. `resolve(id, actual)` calcula el
error. Pero **nadie llama a `resolve`**. No hay mecanismo que observe si la predicción se
cumplió.

Resultado: `calibration_error()` siempre devuelve 0, `accuracy()` siempre devuelve 0.5. El
sistema no puede aprender de sus errores de predicción.

`PredictionEngine::update()` y `calibration()` son stubs.

## Por qué es importante

La calibración es lo que separa un sistema que "dice cosas" de uno que "sabe cuánto sabe". Sin
bucle cerrado, la confianza es una suposición declarada, no una medida.

## Idea

Tres fuentes de resolución, por orden de fiabilidad:

### 1. Resolución por el usuario

El usuario dice si la predicción se cumplió.

```
> ¿va a llover mañana?
Diría que sí, probablemente.
> /resolver 42 si
predicción 42 resuelta: acierto
```

`Nexus::respond()` detecta `/resolver <id> <si|no>` y llama a
`memory().resolve_prediction(id, actual)`. Además llama a `evolution().revise()` sobre los
conceptos del contexto: si la predicción falló, esos conceptos pierden confianza.

### 2. Resolución por observación interna

Si el sistema predice "X causará Y" y luego aprende "X causó Y" como hecho, la predicción se
resuelve automáticamente.

Implementación: al procesar un `Assertion` en `Nexus::learn()`, buscar predicciones abiertas
cuyo contexto solape los conceptos del hecho. Si la conclusión de la predicción coincide con
el objeto del hecho → acierto. Si es incompatible → fallo.

Esto es heurístico y puede equivocarse, así que la confianza del hecho debe superar un umbral
(0.7) antes de resolver.

### 3. Resolución por contradicción

Si el sistema predice algo y luego detecta que ese algo es imposible (contradicción en el
grafo), la predicción falla.

Requiere que `detect_contradictions()` se ejecute tras cada aprendizaje, lo cual es caro.
Alternativa: solo en el ciclo de `evolve()`.

## Diseño

```cpp
// En core/nexus.cpp
void Nexus::resolve_predictions_against(const std::vector<ConceptId>& concepts,
                                        const std::vector<RelationId>& relations) {
    for (auto& record : memory_->predictive().open_predictions()) {
        if (!overlaps(record.context, concepts)) continue;
        const auto outcome = infer_outcome(record, relations);
        if (!outcome.has_value()) continue;
        memory_->resolve_prediction(record.id, *outcome);
        for (auto c : record.context) {
            evolution_->revise(c, *outcome, record.predictedProbability);
        }
    }
}
```

Necesita `PredictiveMemory::open_predictions()` — no existe, hay que añadirlo.

## Qué haría falta

1. `PredictiveMemory::open_predictions()` — devuelve los no resueltos.
2. `Nexus::resolve_predictions_against()` — el resolvedor heurístico.
3. Llamada desde `learn()`.
4. Comando `/resolver` en el CLI.
5. `PredictionEngine::calibration()` real: delegar en `memory().predictive().calibration_error()`.

## Qué la invalidaría

- Si la resolución automática produce más falsos que verdaderos. Test: comparar resoluciones
  automáticas contra resoluciones manuales en un conjunto de prueba.
- Si el coste de escanear predicciones abiertas en cada `learn()` es alto. Con < 1000 abiertas
  es despreciable.

## Métrica de éxito

`calibration_error()` debe bajar de 0.3 (azar) a < 0.15 tras 100 predicciones resueltas. Si no
baja, el sistema no está aprendiendo a calibrar — solo acumulando registros.

## Prioridad

Alta. Es la diferencia entre un sistema que declara confianza y uno que la mide.
