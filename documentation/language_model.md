# Modelo de lenguaje y adquisición web

Dos subsistemas nuevos que responden a dos preguntas distintas:

- **¿Cómo genera lenguaje el sistema?** → `lm/` (red neuronal propia, entrenada por
  gradiente).
- **¿Cómo lee el mundo?** → `acquisition/` (transporte multiplataforma, JS con QuickJS,
  PDF con inflate propio).

---

## 1. `lm/` — el modelo de lenguaje

### 1.1 Arquitectura

```
tokens → embedding (V×D) → GRU (D→H) → softmax (H→V) → siguiente token
```

| Pieza | Archivo | Qué hace |
|---|---|---|
| Tokenizador | `lm/tokenizer.cpp` | vocabulario palabra-nivel, control `<bos>/<eos>/<unk>`, serializable |
| Red | `lm/gru_lm.cpp` | GRU (z, r, n), BPTT, Adam, clipping por norma, gradient check |
| Fachada | `lm/language_model.cpp` | entrenar / generar / perplejidad / (de)serializar |
| Persistencia | `lm/lm_store.cpp` | tabla `lm_models` en el mismo SQLite del resto |

Ecuaciones del GRU (las que implementa `forward`):

```
z_t = σ(Wz x_t + Uz h_{t-1} + bz)
r_t = σ(Wr x_t + Ur h_{t-1} + br)
n_t = tanh(Wh x_t + Uh (r_t ⊙ h_{t-1}) + bh)
h_t = (1 - z_t) ⊙ h_{t-1} + z_t ⊙ n_t
logits = Wo h_t + bo
```

El gradiente se propaga a través del tiempo y se contrasta en cada ejecución de tests
contra diferencias finitas (`NeuralLM::gradient_check`). Ese test es el que sostiene la
confianza en el resto: si el gradiente analítico no coincidiera con el numérico, entrenar
sería ruido y todo lo demás sería decorado.

### 1.2 Entrenamiento

- `LanguageModel::train(text, epochs, window, maxSteps)` corta el texto en ventanas
  solapadas (stride = window/2), baraja las ventanas en cada época y aplica Adam.
- `Nexus::lm_train(text, ...)` añade `text` a un buffer de corpus acotado (2 MB) y decide:
  - si el modelo no existe: construye el vocabulario sobre todo el corpus acumulado;
  - si más del 20 % de los tokens de `text` son `<unk>`: reconstruye vocabulario y pesos
    sobre el corpus acumulado (mejor eso que alimentar UNK para siempre);
  - si no: entrena incrementalmente sobre `text`.
- `web-learn` alimenta el LM con cada documento que se descarga (`web_cycle.cpp`), así que
  leer y hablar son el mismo proceso.

### 1.3 Generación

`LanguageModel::generate(prompt, opts)`:

1. `encode(prompt, addBos=true, addEos=false)`;
2. avanza el estado oculto sobre el prompt;
3. muestrea token a token con:
   - **temperature** (reescala los logits antes del softmax),
   - **top-k** (recorta a los k más probables),
   - **top-p** (núcleo acumulado),
   - **penalización de repetición** sobre los últimos 12 tokens.
4. para en `<eos>` o en `maxTokens`.

`Nexus::lm_respond(input, opts)` arma el prompt con las relaciones del grafo que tocan
las palabras del input y deja que el modelo continúe. Es el puente entre lo simbólico
(lo que el sistema sabe) y lo sub-simbólico (cómo lo dice).

### 1.4 Persistencia

`lm_models(id, created_at, vocab, params, tokens_seen, perplexity, note, blob)`. El blob
es `LanguageModel::serialize()` — pesos, estado de Adam y vocabulario — así que un
`lm_load` reproduce exactamente el estado entrenado. Cada `lm_save` **añade** una fila:
las versiones anteriores siguen en la tabla como historial.

CLI:

```
nexus_cli lm-train <archivo|texto> [--epochs N] [--save data/nexus.db]
nexus_cli lm-generate <prompt> [--load data/nexus.db] [--max N] [--temp X]
                               [--topk K] [--topp P] [--seed S]
nexus_cli lm-info
```

---

## 2. `acquisition/` — leer el mundo

### 2.1 Transporte (`web_fetch.cpp`)

- **Windows**: WinHTTP (TLS incluido), redirecciones, `Content-Type` y URL final.
- **POSIX**: sockets propios + OpenSSL si está disponible (`NEXUS_HAVE_OPENSSL`).
  Sin OpenSSL: HTTP en claro y error explícito ante `https://`.
- `read_response` maneja `Content-Length`, `Transfer-Encoding: chunked` y servidores que
  cierran la conexión; hay tope de bytes (`maxBytes`, 2 MB por defecto).

### 2.2 Ejecución de JavaScript

`js_runtime.cpp` ejecuta los scripts de una página antes de extraer el texto:

- **QuickJS embebido** (`vendor/quickjs/`, quickjs-ng, C11, sin dependencias) si
  `NEXUS_WITH_QUICKJS=ON` (por defecto).
- Si no está compilado o no hay fuentes: puente a `node` externo.
- Si ninguno está: extracción estática y constancia de que hay scripts que no se corrieron.

El DOM es un shim en JS (`js_shim_embed.cpp`): parseo del HTML, `Node`/`Element`/
`TextNode`/`Document`, `innerHTML`/`outerHTML`/`textContent`, `querySelector(All)` con
selectores simples (tag, `#id`, `.class`, `[attr=val]`, `>`, descendiente, comas),
`classList`, `dataset`, `addEventListener`/`dispatchEvent`, `fetch`/`XHR` síncronos
contra el host, `setTimeout`/`setInterval`, `console`, `location`.

Ciclo de ejecución (`render_page_js`):

1. crear runtime + contexto (interrupt handler por timeout);
2. instalar `__nexus_http_request` / `__nexus_http_resolve` (los únicos host APIs);
3. evaluar shim + driver;
4. `__nexus_boot(html)`: parsea y ejecuta los `<script>` en orden;
5. drenar microtasks (`JS_ExecutePendingJob`) y timers (32 rondas máx.);
6. `__nexus_serialize()` → HTML resultante.

Límites: 96 MB de heap, 2 MB de pila, 24 peticiones por página, timeout por interrupción.

### 2.3 PDF

- `inflate.cpp`: inflate RFC 1951 propio (stored, fixed, dynamic) + envoltura zlib con
  verificación de Adler-32. Sin dependencias.
- `pdf_text.cpp`: escaneo de objetos, resolución de `/Length` (directo o por búsqueda),
  decodificación de streams `/FlateDecode`, interpretación de `BT/ET`, `Tf`, `Tj`, `TJ`,
  `'`, `"`, `Td/TD/T*/Tm`, y decodificación por fuente:
  - CMaps `ToUnicode` (`beginbfchar` / `beginbfrange`);
  - fuentes compuestas Type0/Identity-H (códigos de 2 bytes);
  - fallback WinAnsi (cp1252).

### 2.4 El ciclo completo (`web_cycle.cpp`)

```
fetch → ¿PDF? → extract_pdf_text ─┐
        ¿HTML? → render_page_js → html_to_text ─┤→ frases → Nexus::learn
        (otro) → tal cual ──────────────────────┘   └→ Nexus::lm_train
```

El dedupe es por hash de contenido en `web_documents`: un documento ya visto no se vuelve
a aprender.

---

## 3. Tests que lo sostienen

| Test | Qué cubre |
|---|---|
| `lm_gradient_check_matches_finite_differences` | el BPTT es correcto (no es fe) |
| `lm_training_reduces_loss` | el entrenamiento converge |
| `lm_generates_text_after_training` | la generación sale del modelo |
| `lm_serialize_roundtrip_is_exact` | pesos idénticos tras serializar |
| `lm_store_*` | SQLite guarda y devuelve el modelo |
| `nexus_lm_trains_generates_and_survives_sqlite` | integración completa en `Nexus` |
| `zlib_inflate_*` | inflate propio contra `zlib.deflateSync` real |
| `pdf_extracts_plain_text` / `_flate_text` / `_tounicode_cmap` | PDF sin comprimir, comprimido y con CMap |
| `js_runs_inline_script_*`, `js_drains_promises_and_timers`, `js_selector_and_class_list`, `js_survives_a_throwing_script` | QuickJS + shim DOM |

Los fixtures se regeneran con `node tests/fixtures/gen_web_fixtures.js`.
