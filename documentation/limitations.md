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

## 3. El léxico base es pequeño, pero ahora crece con el uso

`Lexicon::seed_common()` registra ~150 palabras. El resto se infiere por sufijo. Un texto con
vocabulario técnico producirá muchos `unresolved` y ambigüedad alta en la primera exposición.

**Estado actual.** `SemanticEngine::learn_unresolved()` registra las formas nuevas que
aparecen en posición sintáctica (sujeto/objeto) con una confianza inicial baja (0.3) que sube
con cada reaparición. El léxico aprendido se persiste con el resto del estado (`save`/`load`).
`Lexicon::contains()` distingue palabras de semilla de palabras aprendidas; las semillas no se
modifican nunca.

**Lo que sigue faltando.** La adquisición no infiere POS de forma robusta: usa posición y
sufijo, no estadística distribucional. Una palabra que solo aparece en posición ambigua no
entra al léxico. Y el sistema no aprende morfología (plurales irregulares, derivaciones).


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

## 6. SQLite (actualizado)

`configuration/nexus.conf` declara `storage.sqlite_path = data/nexus.db` y ahora **sí**
se usa: `Nexus::save_sqlite` / `load_sqlite` persisten concepts, relations, rules, un
log de eventos y documentos web en tablas normalizadas, más un blob de estado exacto y
otro neuronal. La amalgamation oficial de SQLite está vendorizada en `vendor/sqlite3/`.

Lo que sigue siendo cierto: el volcado de texto (`Nexus::save` / `load`) continúa siendo
la vía de round-trip canónica y SQLite guarda un blob derivado de él; las tablas
relacionales son un espejo consultable, no la fuente de verdad.

## 6b. El modelo de lenguaje es propio y pequeño — no es un LLM

`lm/` es una red neuronal real (embedding + celda GRU + softmax) entrenada con
backpropagation a través del tiempo y Adam, verificada con gradient check numérico en la
suite de tests. Genera lenguaje: la continuación de un prompt sale de sus pesos, no de
una plantilla.

Dicho eso, con honestidad sobre lo que es:

- **Tamaño.** Por defecto `dim=32`, `hidden=64`, vocabulario limitado a 4000 tokens. Son
  ~1 M de parámetros, no miles de millones. Es comparable a un modelo de juguete entrenado
  con el texto que el sistema ha leído, no a un modelo preentrenado.
- **Datos.** Aprende de `corpus.txt`, de la conversación y de lo que descarga `web-learn`.
  Con un corpus pequeño repite estructuras del corpus. No hay preentrenamiento.
- **Vocabulario cerrado.** Los tokens se fijan al primer entrenamiento. Si el texto nuevo
  es mayoritariamente desconocido (>20 % UNK), `Nexus::lm_train` reconstruye vocabulario y
  pesos desde el corpus acumulado de la sesión en vez de alimentar UNK indefinidamente.
  El corpus acumulado vive en memoria: no se persiste entre procesos (el modelo sí).
- **`lm_respond` no es razonamiento.** Ancla el prompt con las relaciones del grafo y deja
  que el modelo continúe. Sirve para verificar que la gramática aprendida produce texto
  legible sobre el tema; no sustituye al camino analítico de `respond()`.
- **`respond()` no se ha reescrito.** Sigue usando el realizador simbólico con su
  trazabilidad epistémica. El LM es una vía paralela explícita (`lm_generate`,
  `lm_respond`), no un parche que cambie en silencio lo que el sistema afirma.

## 6c. La adquisición web: JS y PDF sí, pero con límites

El ciclo web (`acquisition/web_cycle.cpp`) despacha por Content-Type: HTML → texto,
`application/pdf` → extractor propio, `text/plain` → tal cual. Para HTML con `<script>`
ejecuta los scripts con QuickJS embebido (vendorizado en `vendor/quickjs/`, C11, sin
dependencias externas) sobre un shim DOM en JS (`acquisition/js_shim_embed.cpp`):
parseo del documento, `createElement`/`innerHTML`/`textContent`, `querySelector(All)`
con selectores simples, `classList`, `fetch`/XHR síncronos, promesas y timers drenados
antes de serializar.

Lo que **no** hace, y conviene saber antes de confiar en ello:

- **Shim DOM, no navegador.** Sin layout, sin CSS, sin canvas/WebGL, sin `IntersectionObserver`.
  Un SPA que solo pinta con un framework pesado puede quedar vacío. Los scripts que
  requieren APIs no implementadas fallan: el error se registra en `JsRenderResult::error`
  y se sigue con lo que haya.
- **Solo GET desde la página.** Un `fetch(..., {method:'POST'})` devuelve `null` en vez de
  simular éxito. El transporte (`fetch_url`) también es GET.
- **Timeout por interrupción.** QuickJS corta a los `timeout_ms` (8 s por defecto) y hay
  límite de memoria (96 MB) y de número de peticiones por página (24).
- **PDF sin OCR.** Extrae texto de streams sin comprimir y FlateDecode (inflate propio),
  con CMaps `ToUnicode` (`bfchar`/`bfrange`), fuentes Type0/Identity-H y fallback WinAnsi.
  Un PDF escaneado (solo imágenes) o cifrado no da texto: devuelve error explícito.
- **Multiplataforma con matiz.** Windows usa WinHTTP; POSIX usa sockets propios y TLS vía
  OpenSSL si `find_package(OpenSSL)` lo encuentra. Sin OpenSSL, en POSIX hay HTTP en claro
  y `fetch_url` devuelve error explícito al pedir `https://`.
- **`html_to_text` sigue siendo heurístico.** Quita tags/scripts/estilos y corta por
  puntuación; no es un parser HTML completo. Descarta fragmentos <16 caracteres y URLs.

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
## 11. La evaluación existe, pero mide de forma desigual

`evaluation/` contiene 12 baterías y un ejecutable (`nexus_eval`) que las corre por separado.
Los informes se escriben en `evaluation/report_*.json`.

**Estado actual de los verificadores.**

- `generalization` usa `PertinenceVerifier`: exige que el sujeto y el predicado estén ligados
  en la misma oración de la respuesta. Un eco de hechos sueltos **no** pasa. Resultado honesto
  hoy: **7/8** (87.5%). Los dos fallos (`g04` resuelto, `g07` pendiente) están documentados en
  §13.
- `synthesis` y `code` usan verificación por compilador real (`emit::verify()` con
  `python -c "import ast; ast.parse(...)"`, `node --check`, `g++ -fsyntax-only`).
- `baseline`, `code_comprehension` y `false_positive` siguen usando `contains` (presencia de
  término). Son baterías donde el término esperado **es** la propiedad, pero conviene migrarlas
  cuando se pueda verificar semánticamente.

**Lo que sigue faltando.**

- Los informes se generan por batería con timestamps distintos. `final_report` agrega leyendo
  informes previos que pueden ser de una corrida anterior. No hay un `nexus_eval --all` que
  garantice consistencia entre informes.
- No hay comparación contra línea base externa ni contra versiones anteriores del propio
  sistema.
- La calibración de predicciones (`PredictiveMemory`) no se mide en el benchmark.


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
## 13. Limitaciones descubiertas durante la ejecución de fases 1-7

Estas no estaban en la auditoría original. Salieron al ejecutar las fases y se documentan
aquí para que no se pierdan.

### 13.1 Contradicciones semánticas no formales

`AtomStore::detect_contradictions()` detecta ciclos `IsA`, propiedades conflictivas y evidencia
equilibrada. Desde la fase de cobro de DEUDA-04 también detecta **categorías mutuamente
excluyentes**, pero solo cuando el corpus contiene una partición explícita
(`"un animal es mamífero, ave, reptil o pez"`). Sin esa evidencia, `perro es animal` + `perro es
ave` no se marca como contradictorio. Es comportamiento epistémicamente correcto: el motor no
inventa exclusividades. La batería `g07` documenta esta limitación.

### 13.2 Desambiguación automática de sentidos pendiente

`Nexus::teach_sense(word, sense_id, context)` permite declarar sentidos explícitos. La
infraestructura existe (`Concept::sense_id()`, índice `canonical#sense` en `AtomStore`,
desambiguación por `ctx:` en `respond()`). Lo que **no** existe es la derivación automática:
el sistema no infiere cuándo dos usos de la misma palabra son sentidos distintos. Requiere
acumular evidencia entre turnos y decidir cuándo crear un sentido nuevo.

### 13.3 `transfer()` describe pero no materializa

`GeneralizationEngine::transfer()` valida estructuralmente y rellena los 7 campos del
`TransferResult`, pero no crea relaciones en el store. La materialización es trabajo pendiente
(fase 9 del plan). Hoy la transferencia es una hipótesis validada, no un hecho aplicado.

### 13.4 Verificación HTTP no ejecutada en vivo

Los endpoints `/v1/*` de `interfaces/server_main.cpp` compilan y sus handlers son funciones
puras, pero **no se han verificado por HTTP en ejecución** durante el desarrollo. El arranque
del server bloquea el shell del sandbox de pruebas. Pendiente de verificación en un entorno
que permita levantar el proceso y hacer `curl`.

### 13.5 Conexiones B2 sin test unitario dedicado (DEUDA-09)

La fase B2 conectó tres componentes que existían pero no participaban del flujo conversacional:

- **Bucle predictivo cerrado.** Tras cada `learn()`, se resuelven las predicciones abiertas cuyo
  contexto intersecta con los conceptos aprendidos (`nexus.cpp`, tras el aprendizaje).
- **Descubrimiento en `learn()`.** Cada 8 llamadas a `learn()` se invocan `find_patterns()` y
  `generate_hypotheses()` sobre el grafo actual.
- **Evolución.** `acquire()` ya estaba conectada; `resolve_conflict()` se invoca en
  contradicciones de `Property`.

Las tres conexiones son observables por log (`"bucle predictivo: N resueltas"`,
`"descubrimiento: N patrones, M hipotesis"`), pero **no tienen test unitario que las afirme**.
La suite pasa sin regresión, pero la cobertura de estas tres rutas es indirecta. Pendiente:
añadir tests que verifiquen que el contador de predicciones resueltas sube tras un `learn()`
relevante, y que el descubrimiento se dispara cada 8 aprendizajes.

### 13.6 Tokenización de sintagmas nominales limitada (DEUDA-08, parcialmente mitigada)

El parser tokeniza por palabra individual. Los sintagmas nominales de dos palabras
(`ser vivo`, `ser humano`, `campo magnético`, `inteligencia artificial`, `red neuronal`) se
resuelven con una regla específica: cuando el paciente de una cópula es un adjetivo precedido
por `ser`, se fusiona como concepto compuesto y se suprime el `amod` espurio. La lista de
bigramas copulativos reconocidos es cerrada (`ser vivo`, `ser humano`, `ser animado`,
`ser consciente`). Los sintagmas que no encajan en esa regla siguen rompiéndose en dos tokens
independientes. Una solución general requeriría un tokenizador de multi-palabra con
reconocimiento de sintagmas nominales por POS.

---

## Lo que sí funciona

Para no ser solo negativo:

- **Aprender definiciones y cadenas taxonómicas.** "un perro es un animal" + "un animal es un
  ser vivo" → el sistema deduce que un perro es un ser vivo. Verificado en tests.
- **Detección de contradicciones.** Ciclos `is_a`, propiedades conflictivas, evidencia
  equilibrada, y categorías mutuamente excluyentes cuando hay partición explícita. Verificado
  en tests.
- **Razonamiento causal.** "la lluvia causa suelo mojado" → pregunta por el suelo mojado →
  responde lluvia. Verificado.
- **Reconocer lo que no sabe.** `Undecidable` con lista de conocimiento requerido. Verificado.
- **Mantener foco conversacional.** "el perro come carne" → "¿y eso?" resuelve el referente.
  Verificado.
- **Persistencia completa.** Guardar y cargar el grafo sin pérdida, incluyendo el léxico
  aprendido y los sentidos explícitos. Verificado.
- **Aprendizaje léxico incremental.** Palabras nuevas en posición sintáctica entran al léxico y
  sobreviven a `save`/`load`. Verificado en tests.
- **Separación de sentidos explícita.** `teach_sense()` crea conceptos distintos para la misma
  forma léxica. Verificado en tests.
- **Generación de código verificada por compilador.** `emit::verify()` invoca Python, Node y
  g++ reales cuando están disponibles; si no, marca `available=false` sin penalizar. Verificado.
- **Sintagmas copulativos.** "un animal es un ser vivo" produce `animal IsA ser vivo` como
  concepto compuesto, no `animal IsA vivo`. Verificado en vivo.
- **Respuesta a preguntas de similitud.** "qué tienen en común un perro y un gato" liga ambos
  sujetos con el predicado compartido en una sola cláusula. Verificado en vivo.
- **Materialización de transferencias.** `transfer_structural()` copia las relaciones de la
  forma compartida al concepto destino con `Provenance::inference` y confianza reducida.
  Verificado en tests.
- **Propagación de contradicciones al razonamiento.** Las inferencias cuyas premisas o
  conclusión están en disputa se marcan `disputed` y bajan al 50% de confianza. Verificado en
  tests.
- **Latencia.** Ciclo cognitivo completo en decenas de milisegundos. Es un motor simbólico:
  eso es su ventaja sobre un LLM.

El sistema es honesto sobre sus límites porque el diseño lo obliga a serlo. Eso es,
probablemente, lo más valioso que tiene.
