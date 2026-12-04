# Arquitectura de NEXUS Alpha

## 1. Principio rector

El lenguaje es un canal de entrada/salida, no el sustrato del pensamiento. NEXUS piensa en
estructuras —conceptos, relaciones, confianzas— y traduce a lenguaje solo al final.

Esto tiene una consecuencia de diseño: el `SemanticEngine` es un *perceptor*, no un motor de
razonamiento. Su trabajo termina cuando produce un `SemanticFrame`. A partir de ahí, todo
ocurre sobre el grafo.

## 2. Capas

```
┌─────────────────────────────────────────────────────────────┐
│  interfaces/          CLI, Python bindings                  │
├─────────────────────────────────────────────────────────────┤
│  core/                Nexus: orquestador de todo            │
├─────────────────────────────────────────────────────────────┤
│  self_organizing_cognition/   meta-cognición: ¿cómo pensar? │
│  cognitive_synthesis/         coordinación de motores       │
│  cognitive_evolution/         aprendizaje y consolidación   │
├─────────────────────────────────────────────────────────────┤
│  intuitive_core/      rápido, asociativo, no verifica       │
│  analytical_core/     lento, riguroso, verifica             │
├─────────────────────────────────────────────────────────────┤
│  reasoning_engine/    6 modos de inferencia                 │
│  prediction_engine/   escenarios e incertidumbre            │
│  discovery_engine/    recombinación y patrones              │
│  decision_engine/     evaluación de alternativas            │
├─────────────────────────────────────────────────────────────┤
│  semantic_engine/     texto → SemanticFrame                 │
│  language_engine/     Thought → texto                       │
├─────────────────────────────────────────────────────────────┤
│  memory_engine/       episódica, semántica, procedimental,  │
│                       asociativa, predictiva                │
├─────────────────────────────────────────────────────────────┤
│  cognitive_atoms/     Concept, Relation, Hypothesis,        │
│                       Evidence, AtomStore                   │
├─────────────────────────────────────────────────────────────┤
│  infrastructure/      log, config, ids, clock, errores      │
└─────────────────────────────────────────────────────────────┘
```

Las flechas de dependencia van siempre hacia abajo. `cognitive_atoms` no sabe que existe
`reasoning_engine`. `infrastructure` no sabe que existe nada más.

## 3. El ciclo cognitivo

`CognitiveSynthesis::think()` ejecuta seis fases:

1. **Recalling** — `MemoryEngine::recall()` combina episodios, propagación semántica,
   asociaciones y procedimientos aplicables.
2. **Discovering** — `IntuitiveCore::think()` genera intuiciones por reconocimiento,
   asociación, transferencia y generación de posibilidades.
3. **Reasoning** — `AnalyticalCore::verify_all()` somete cada intuición a verificación:
   ¿hay contradicción? ¿hay soporte en el grafo? ¿hay camino causal?
4. **Reasoning (profundo)** — `ReasoningEngine::reason()` corre los seis modos sobre las
   premisas y fusiona conclusiones.
5. **Deciding** — `DecisionEngine::decide()` puntúa las conclusiones por valor esperado,
   riesgo, coste y confianza.
6. **Integrate** — se agrega confianza, se mide incertidumbre, se detecta desacuerdo.

El resultado es un `Thought`, no una cadena de texto.

## 4. Resolución de desacuerdos

Si el núcleo intuitivo propone algo que el analítico rechaza, `think()` marca
`thought.contested = true`. Entonces `resolve_disagreement()`:

1. Filtra las intuiciones refutadas.
2. Re-ejecuta el razonamiento solo con las aceptadas.
3. Si el resultado es consistente, devuelve un pensamiento limpio.
4. Si no, conserva ambas lecturas y **baja la confianza un 20 %**.

No se fuerza una respuesta. Un sistema que admite "no lo sé" es más útil que uno que inventa.

## 5. Rutas cognitivas adaptativas

`SelfOrganizingCognition::plan()` decide qué motores activar según el tipo de problema:

| Problema | Intuición | Analítico | Modos | Presupuesto |
|----------|-----------|-----------|-------|-------------|
| Clasificación | ❌ | ✅ | Deductivo, Inductivo | 2 s |
| Explicación | ✅ | ✅ | Abductivo, Causal, Deductivo | 5 s |
| Predicción | ✅ | ✅ | Causal, Probabilístico | 8 s |
| Comparación | ✅ | ✅ | Analógico, Deductivo | 3 s |
| Descubrimiento | ✅ | ✅ | Analógico, Inductivo | 10 s |
| Verificación | ❌ | ✅ | Deductivo, Probabilístico | 4 s |
| Definición | ❌ | ✅ | Deductivo | 1.5 s |

Verificar desactiva la intuición a propósito: un hunch no es evidencia.

## 6. Modelo de confianza

Tres piezas:

- **`Confidence::value`** — probabilidad calibrada en [0,1].
- **`Confidence::mass`** — peso total de la evidencia acumulada.
- **`Confidence::volatility`** — cuánto ha oscilado la creencia.

La actualización usa suavizado de Laplace:

```
value = (positivos + 1) / (total + 2)
```

Esto garantiza que ninguna cantidad finita de evidencia produzca certeza absoluta. Es
deliberado: un sistema que cree al 100 % no puede aprender.

## 7. Procedencia

Todo átomo lleva un `Provenance`:

```cpp
struct Provenance {
    Source source;              // UserInput, Inference, Observation,
                                // Import, Synthesis, Evolution
    std::string detail;
    TraceId trace;              // operación que lo creó
    std::vector<ConceptId> derived_from;
    std::int64_t createdAtMs;
};
```

Sin esto, la evolución cognitiva no puede revisar creencias: no sabría qué revisar ni por qué.

## 8. Persistencia

`Nexus::save()` serializa el grafo completo a un formato de líneas:

```
NEXUS_STATE_V1
concepts N
C id|nombre|tipo|canónico|confianza|masa|features
relations N
R from|to|tipo|etiqueta|peso|confianza
MEMORY
NEXUS_MEMORY_V1
...
```

Es texto plano, legible y diffeable. SQLite está en el plan de configuración
(`memory.sqlite_path`) pero no implementado todavía: para el volumen actual, un archivo de
texto es más simple y más depurable.

## 9. Concurrencia

`ExecutionContext` transporta cancelación y presupuesto por todo el ciclo. Cada motor llama a
`ctx.budget_exhausted()` antes de trabajo caro. El `Logger` es thread-safe con buffer circular.

Los motores **no** son thread-safe entre sí: comparten `AtomStore`. La paralelización real
(fase 13 del plan, "procesamiento paralelo") requeriría particionar el grafo o añadir
read-write locks al store. No está implementado.
