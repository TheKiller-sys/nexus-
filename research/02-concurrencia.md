# 02 — Concurrencia del ciclo cognitivo

## Problema

`CognitiveSynthesis::think()` es secuencial. Cada fase espera a la anterior. En un ciclo típico:

```
recall       ~1 ms
intuit       ~2 ms
verify       ~3 ms
reason       ~15 ms   ← dominante
decide       ~1 ms
```

`reason` domina porque corre seis modos sobre todas las premisas. Los seis modos son
**independientes entre sí**: ninguno lee lo que produce otro.

## Idea

Paralelizar los modos de razonamiento. No el ciclo entero.

```
                 ┌─ Deductivo ────┐
                 ├─ Inductivo ────┤
premisas ────────┼─ Abductivo ────┼──► fusión ──► poda
                 ├─ Analógico ────┤
                 ├─ Causal ───────┤
                 └─ Probabilístico┘
```

Cada modo lee del `AtomStore` y escribe en su propio `std::vector<Inference>`. La fusión ocurre
después, en un solo hilo.

## El problema real: `AtomStore` no es thread-safe

Los modos de razonamiento **leen** del store pero algunos **escriben**:

- `DeductiveReasoner::materialize()` añade relaciones.
- `ReasoningEngine::reason()` no escribe, pero `reason_with()` tampoco.

Si solo se paraleliza `reason()` (no `materialize()`), todos los modos son de solo lectura.
Eso hace la paralelización trivialmente segura: `const AtomStore&` compartido, sin locks.

### Verificación

Revisar cada método llamado desde `reason()`:

- `DeductiveReasoner::classify()` — const ✅
- `InductiveReasoner::generalize()` — const ✅
- `AbductiveReasoner::explain()` — const ✅
- `AnalogicalReasoner::find_analogies()` / `transfer()` — const ✅
- `CausalReasoner::effects_of()` — const ✅
- `ProbabilisticReasoner::propagate()` — const ✅

Todos son `const`. La paralelización es segura sin modificar el store.

## Diseño

```cpp
std::vector<std::future<std::vector<Inference>>> futures;
futures.push_back(pool.submit([&]{ return run_deductive(premises); }));
futures.push_back(pool.submit([&]{ return run_inductive(premises); }));
// ...
for (auto& f : futures) {
    auto batch = f.get();
    all.insert(all.end(), batch.begin(), batch.end());
}
```

Un `ThreadPool` simple en `infrastructure/`. `std::async` es tentador pero no controla el
número de hilos.

## Qué haría falta

1. `infrastructure/thread_pool.hpp/cpp` — pool con cola y `submit`.
2. Cambiar `ReasoningEngine::reason()` para usar el pool.
3. Medir: ¿el speedup justifica la complejidad?

## Qué la invalidaría

- Si el coste de crear futuros y sincronizar supera el ahorro. Con ciclos de ~15 ms, el overhead
  de thread pool (~50 µs por tarea) es despreciable.
- Si la contención en el `AtomStore` (aunque sea de lectura) causa falsa compartición de caché.
  Test: medir con `perf` o equivalente.

## Riesgo

Paralelizar introduce no-determinismo en el orden de las inferencias. `dedupe()` ordena por
confianza, así que el resultado final debería ser idéntico. Pero si dos modos producen la misma
conclusión con la misma confianza, el desempate depende del orden de llegada.

**Mitigación:** en `dedupe()`, desempatar por `(conclusion.value(), relation)` en vez de por
orden de inserción. Eso hace el resultado determinista independientemente del orden.

## Prioridad

Media. El sistema responde en < 50 ms. Paralelizar lo bajaría a ~20 ms. No es crítico para la
funcionalidad, pero es el prerrequisito para escalar a grafos grandes.
