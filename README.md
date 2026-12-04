# NEXUS Alpha

Arquitectura experimental de inteligencia artificial sintética. Núcleo cognitivo en C++20,
sin dependencia de ningún LLM externo para pensar.

## Qué es y qué no es

**Es** un motor cognitivo simbólico-conexionista: un grafo de conceptos con relaciones tipadas,
seis modos de razonamiento, memoria en cinco capas, dos núcleos (intuitivo y analítico) que se
corrigen entre sí, y una capa de auto-organización que decide *cómo* pensar cada problema.

**No es** un LLM. No hay transformers, ni entrenamiento por gradiente, ni miles de millones de
parámetros. No va a mantener una conversación de propósito general. Va a razonar sobre lo que
se le enseña, de forma trazable y auditable.

Esa es la apuesta del proyecto: el pensamiento ocurre en las estructuras, no en el texto.

## Estado

| Fase | Subsistema | Estado |
|------|-----------|--------|
| 1 | Fundamentos arquitectónicos | ✅ |
| 2 | Cognitive Atoms | ✅ |
| 3 | Semantic Engine | ✅ |
| 4 | Memory Engine | ✅ |
| 5 | Reasoning Engine | ✅ |
| 6 | Prediction Engine | ✅ |
| 7 | Discovery Engine | ✅ |
| 8 | Decision Engine | ✅ |
| 9 | Intuitive Core | ✅ |
| 10 | Analytical Core | ✅ |
| 11 | Cognitive Synthesis | ✅ |
| 12 | Cognitive Evolution | ✅ |
| 13 | Self-Organizing Cognition | ✅ |
| 14 | Language Engine | ✅ |
| 15 | Integración + tests | ✅ |

## Compilar

```bash
# Linux / macOS
./scripts/build.sh Release

# Windows
.\scripts\build.ps1 -BuildType Release

# Con bindings de Python (requiere pybind11)
./scripts/build.sh Release --python
```

Requisitos: CMake ≥ 3.20, compilador con C++20 (GCC 11+, Clang 14+, MSVC 19.30+).

## Probar

```bash
./scripts/test.sh
# o directamente
ctest --test-dir build --output-on-failure
```

## Usar

```bash
# Conversación interactiva
./scripts/chat.sh

# Una consulta
./build/nexus_cli ask "¿qué es un perro?"

# Enseñar un hecho
./build/nexus_cli learn "un perro es un animal"

# Ciclo de descubrimiento
./build/nexus_cli discover 5

# Informe de integridad
./build/nexus_cli health
```

Desde Python:

```python
from python.nexus_client import Nexus

n = Nexus()
n.learn("un perro es un animal")
n.learn("un animal es un ser vivo")
print(n.ask("¿qué es un perro?"))
print(n.health().summary)
```

## Arquitectura

```
percepción          cognición                    producción
──────────          ─────────                    ──────────
SemanticEngine ──►  MemoryEngine ──┐
     │                              │
     │              IntuitiveCore ──┤
     │                    ▼         │
     └────────────►  AnalyticalCore ─┴──► CognitiveSynthesis ──► LanguageEngine
                          │                    │
                    ReasoningEngine            │
                    (6 modos)                  ▼
                          │            SelfOrganizingCognition
                    DiscoveryEngine            │
                    PredictionEngine           ▼
                          │            CognitiveEvolution
                    DecisionEngine
```

Ningún motor llama a otro directamente salvo a través de su fachada. El `AtomStore` es el
único estado compartido, y solo se accede a él mediante su API.

## Principios de diseño

1. **Trazabilidad total.** Cada átomo lleva `Provenance`: de dónde vino, qué operación lo creó,
   de qué conceptos se derivó. Nada es anónimo.
2. **Confianza calibrada.** Toda creencia tiene `value` (probabilidad) y `mass` (evidencia
   acumulada). Una sola observación no produce certeza.
3. **Contradicción explícita.** El sistema busca activamente ciclos `is_a`, propiedades
   conflictivas y evidencia equilibrada. Prefiere saber que se contradice a ignorarlo.
4. **Asimetría del error.** Equivocarse pesa el doble que acertar en la revisión de creencias.
5. **Intuición sin autoridad.** El núcleo intuitivo nunca decide: propone. Su confianza está
   topada en 0.6 por diseño.
6. **Rutas adaptativas.** Verificar un hecho desactiva la intuición. Descubrir la activa. El
   presupuesto cambia según el tipo de problema.

## Documentación

- [`documentation/architecture.md`](documentation/architecture.md) — arquitectura detallada
- [`documentation/subsystems.md`](documentation/subsystems.md) — referencia de cada motor
- [`documentation/algorithms.md`](documentation/algorithms.md) — los algoritmos y por qué
- [`documentation/limitations.md`](documentation/limitations.md) — qué no hace y por qué

## Licencia

Experimental. Úsalo, rómpelo, repórtalo.
