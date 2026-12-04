# 04 — Adquisición de vocabulario desde el uso

## Problema

`Lexicon` tiene ~150 palabras sembradas. Todo lo demás se infiere por sufijo. Un texto con
vocabulario no trivial produce muchos `unresolved` y ambigüedad alta.

`Lexicon::add()` permite enseñar palabras explícitamente, pero eso es manual y no escala.

## Idea

Aprender el léxico del propio uso: cada vez que una palabra aparece en un contexto sintáctico
claro, reforzar su categoría gramatical inferida.

### Mecanismo

Cada `LexEntry` ya tiene `frequency`. Añadir un contador por POS:

```cpp
struct LexEntry {
    std::string lemma;
    PartOfSpeech pos;
    std::vector<std::string> features;
    double frequency;
    std::unordered_map<PartOfSpeech, double> posEvidence;  // NUEVO
};
```

Cuando el parser asigna una palabra a una posición:

- Si está entre determinante y verbo → evidencia de `Noun`.
- Si sigue a un sujeto y precede a un objeto → evidencia de `Verb`.
- Si precede a un sustantivo y concuerda → evidencia de `Adjective`.

Acumular evidencia. Cuando una categoría supera a las demás por un margen, la palabra se
"fija" en el léxico.

### Ejemplo

Primera vez: "el zorblax come carne". `zorblax` es desconocida → se infiere `Noun` (por
defecto). Se registra evidencia `Noun += 1`.

Segunda vez: "el zorblax corre". Otra vez entre determinante y verbo → `Noun += 1`.

Tercera vez: "vi un zorblax". Tras determinante → `Noun += 1`.

Tras 3 usos, `zorblax` está fijada como sustantivo con frecuencia 3. La próxima vez que
aparezca, no hay ambigüedad.

## Por qué funciona

El contexto sintáctico es una señal fuerte y barata. El parser ya lo calcula. Solo hay que
explotarlo.

No requiere estadística sofisticada: es conteo con umbral.

## Qué haría falta

1. Añadir `posEvidence` a `LexEntry`.
2. `Lexicon::reinforce(word, pos, weight)` — acumula evidencia.
3. Llamada desde `SemanticEngine::build_frame()` tras el parseo.
4. `Lexicon::promote(word)` — fija la categoría cuando el margen es suficiente.
5. Serializar el léxico aprendido junto con el estado (hoy no se guarda).

## Qué la invalidaría

- Si el parser se equivoca lo suficiente como para reforzar categorías erróneas. Test: medir
  precisión de POS en un corpus pequeño etiquetado a mano.
- Si el vocabulario crece sin límite y consume memoria. Mitigación: decaimiento de frecuencia
  (palabras no vistas en N turnos pierden peso).

## Riesgo de circularidad

El parser usa el léxico para parsear, y el parseo refuerza el léxico. Si el parser comete un
error sistemático, el léxico lo amplifica.

**Mitigación:** solo reforzar cuando el contexto es inequívoco. Si hay dos lecturas posibles,
no reforzar ninguna. La ambigüedad debe ser una señal de "no aprender", no de "aprender al
azar".

## Prioridad

Media. Mejora la calidad de la percepción, pero el sistema funciona sin ello. Es el prerrequisito
para manejar texto real en vez de frases de laboratorio.
