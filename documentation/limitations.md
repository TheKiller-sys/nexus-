# Limitaciones de NEXUS Alpha

Documento incómodo pero necesario. Lo que sigue es lo que este sistema **no** hace, con
honestidad sobre por qué.

## 1. No es comparable a un LLM

El plan original pedía "capacidades funcionales comparables a las de los grandes modelos
lingüísticos". Eso no se consigue con un blueprint, ni con 15 fases, ni con C++.

Un LLM de 70B parámetros ha visto billones de tokens. NEXUS ha visto lo que le escribas en
una sesión. La diferencia no es de arquitectura: es de escala de datos y de método de
adquisición de conocimiento.

Lo que NEXUS sí ofrece, y un LLM no: **trazabilidad completa**. Cada conclusión se puede
descomponer en premisas, reglas y evidencias. Puedes preguntar "¿por qué crees eso?" y obtener
una respuesta verificable.

## 2. El parser es superficial

`Parser::parse()` produce dependencias de un nivel: sujeto, verbo, objeto, modificadores
directos. No maneja:

- Oraciones subordinadas ("el perro que ladró ayer come").
- Coordinación compleja ("Juan y María compraron pan y vino").
- Elipsis ("Juan come carne y María pescado").
- Orden no canónico ("carne come el perro" — se interpretaría mal).

Es un parser de reglas, no estadístico. Funciona para frases simples y declarativas. Para
texto real, falla.

## 3. El léxico es pequeño

`Lexicon::seed_common()` registra ~150 palabras. El resto se infiere por sufijo. Un texto con
vocabulario técnico producirá muchos `unresolved` y ambigüedad alta.

**Qué hacer al respecto.** `Lexicon::add()` permite enseñar palabras. Un sistema de adquisición
de vocabulario desde el uso (frecuencia + contexto) sería la solución correcta; no está
implementado.

## 4. La deduplicación es O(n²)

`detect_duplicates()` compara todos los pares. Con 200 000 conceptos (el límite configurado)
eso son 20 000 millones de comparaciones. Inviable.

**Mitigación actual:** solo compara mismo tipo y solo con features no vacías. Sigue siendo
demasiado lento por encima de ~2000 conceptos.

**Solución correcta:** LSH (Locality-Sensitive Hashing) sobre los vectores de features, o un
índice invertido por feature. No implementado.

## 5. No hay concurrencia real

El plan pedía "procesamiento concurrente y asíncrono" (fase 13). No existe.

`AtomStore` no tiene locks. Los motores lo mutan directamente. Paralelizar el ciclo cognitivo
requeriría:

1. Read-write locks en el store, o
2. Particionar el grafo por subdominios, o
3. Un modelo de actores donde cada motor tiene su copia y se sincroniza.

Ninguna de las tres está hecha. `ExecutionContext` transporta cancelación y presupuesto, que
son los prerrequisitos, pero no hay hilos.

## 6. No hay SQLite

`configuration/nexus.conf` declara `memory.sqlite_path = data/nexus.db` pero nada lo lee.
La persistencia actual es texto plano (`Nexus::save` / `load`).

Para el volumen actual es suficiente y más depurable. Para crecer, hace falta SQLite o similar.

## 7. La calibración predictiva no cierra el bucle

`PredictiveMemory` guarda predicciones y permite resolverlas, calculando error y precisión.
Pero **nadie resuelve predicciones automáticamente**. No hay un mecanismo que observe el mundo
y confirme si la predicción se cumplió.

`PredictionEngine::update()` y `calibration()` son stubs que devuelven valores neutros. El
bucle de aprendizaje desde errores de predicción está abierto.

## 8. El descubrimiento produce ruido

`DiscoveryEngine::generate_hypotheses()` genera propuestas desde patrones y analogías. Muchas
serán triviales o absurdas. El filtro es `novelty_threshold` (0.55) y el score de la hipótesis,
pero no hay un mecanismo de poda agresivo.

En la práctica, `discover` en un grafo pequeño devuelve poco o nada útil. En un grafo grande
devolvería demasiado. El punto medio requiere curación.

## 9. La evolución cognitiva es conservadora

`CognitiveEvolution` refuerza, revisa y consolida. Pero no **reestructura**: no crea nuevas
relaciones por sí misma, no reorganiza la taxonomía, no descubre que dos conceptos que creía
distintos son el mismo (eso lo hace `consolidate`, pero solo por similitud de features).

El plan pedía "aprendizaje interdisciplinario" y "adaptación de estrategias". Lo segundo está
(parcialmente). Lo primero no.

## 10. La generación de lenguaje es plantillesca

`LanguageGenerator::realize()` compone frases desde plantillas con hedges. No hay gramática de
generación, ni variación estilística real, ni planificación del discurso.

Produce texto correcto y honesto, pero monótono. Para respuestas de una o dos frases funciona.
Para explicaciones largas, no.

## 11. Sin evaluación cuantitativa

`evaluation/` existe como directorio vacío. No hay benchmarks, ni métricas de precisión, ni
comparación contra líneas base.

Las únicas métricas reales son:

- Latencia (`Response::elapsedMs`, típicamente < 50 ms).
- Tasa de éxito por tipo de problema (`SelfOrganizingCognition::efficiency_report`).
- Calibración de predicciones (no conectada).

Sin benchmarks, no se puede afirmar que el sistema "funciona". Solo que compila y pasa tests
unitarios.

## 12. El bootstrap es mínimo

`Nexus::seed_ontology()` crea 8 conceptos base: cosa, entidad, propiedad, acción, estado,
abstracto, animal, ser vivo. Es suficiente para que el sistema no arranque vacío, pero no es
una ontología.

Un sistema que arranca sin conocimiento del mundo solo puede razonar sobre lo que se le enseña
explícitamente. Eso es coherente con la filosofía del proyecto, pero limita mucho lo que puede
hacer en una sesión corta.

---

## Lo que sí funciona

Para no ser solo negativo:

- **Aprender definiciones y cadenas taxonómicas.** "un perro es un animal" + "un animal es un
  ser vivo" → el sistema deduce que un perro es un ser vivo. Verificado en tests.
- **Detección de contradicciones.** Ciclos `is_a`, propiedades conflictivas, evidencia
  equilibrada. Verificado en tests.
- **Razonamiento causal.** "la lluvia causa suelo mojado" → pregunta por el suelo mojado →
  responde lluvia. Verificado.
- **Reconocer lo que no sabe.** `Undecidable` con lista de conocimiento requerido. Verificado.
- **Mantener foco conversacional.** "el perro come carne" → "¿y eso?" resuelve el referente.
  Verificado.
- **Persistencia completa.** Guardar y cargar el grafo sin pérdida. Verificado.
- **Latencia.** Ciclo cognitivo completo en decenas de milisegundos. Es un motor simbólico:
  eso es su ventaja sobre un LLM.

El sistema es honesto sobre sus límites porque el diseño lo obliga a serlo. Eso es,
probablemente, lo más valioso que tiene.
