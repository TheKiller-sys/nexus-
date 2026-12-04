# Líneas de investigación abiertas

Este directorio es para hipótesis que no están implementadas pero que la arquitectura admite.
Cada archivo debe describir: la idea, por qué encaja, qué haría falta y qué la invalidaría.

## Índice

| Archivo | Tema | Estado |
|---------|------|--------|
| `01-similitud-escalable.md` | LSH para deduplicación O(n) | propuesta |
| `02-concurrencia.md` | Paralelización del ciclo cognitivo | propuesta |
| `03-bucle-predictivo.md` | Cerrar el bucle de calibración | propuesta |
| `04-adquisicion-vocabulario.md` | Aprender léxico del uso | propuesta |
| `05-evaluacion.md` | Benchmarks y métricas | bloqueante |

## Regla

Una idea entra aquí cuando:

1. El código actual la admite sin rediseño.
2. Hay una forma de medir si funciona.
3. Se sabe qué la invalidaría.

Si no cumple las tres, es una ocurrencia, no una línea de investigación.
