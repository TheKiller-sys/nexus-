# 01 — Similitud escalable con LSH

## Problema

`AtomStore::detect_duplicates()` es O(n²). `add_or_merge()` compara contra todos los conceptos
del mismo tipo. Con más de ~2000 conceptos, esto es el cuello de botella del sistema.

## Idea

Locality-Sensitive Hashing sobre los vectores de features dispersas.

Cada concepto tiene `features_`: un vector disperso de `(clave, peso)`. Dos conceptos con
coseno alto deben caer en el mismo bucket con probabilidad alta.

### Esquema

Random Hyperplane LSH para similitud coseno:

1. Generar `k` hiperplanos aleatorios en el espacio de features (dimensionalidad = tamaño del
   vocabulario de features).
2. Para cada concepto, calcular `k` bits: `signo(dot(hiperplano_i, features))`.
3. Bucket = los `k` bits concatenados.
4. Candidatos = conceptos en el mismo bucket.

Con `k = 16`, dos conceptos con coseno 0.9 colisionan con probabilidad ~0.98. Con coseno 0.5,
~0.5. Es exactamente lo que queremos: alto recall en la zona de interés, bajo en el resto.

### Coste

- Construcción: O(n * k * densidad).
- Consulta: O(1) para el bucket + O(bucket_size) para verificar.
- Con `k = 16` y `n = 200 000`, los buckets tienen ~3 elementos de media.

## Encaje

`AtomStore` ya tiene `canonicalIndex_` como índice exacto. LSH sería un segundo índice, en
paralelo, consultado solo cuando el canónico falla. No rompe nada existente.

## Qué haría falta

1. `infrastructure/lsh.hpp` — hiperplanos, hashing, buckets.
2. Un vocabulario de features estable (mapear `string → índice`). Ya existe implícitamente:
   todas las claves de features del store.
3. Reconstruir el índice cuando el vocabulario crece (o usar hashing de la clave, no índice).

La opción más simple: hashear el string de la clave a 64 bits y usar esos bits como
coordenadas. Evita mantener vocabulario. Pierde precisión por colisiones, pero con 64 bits y
~10 000 claves distintas la probabilidad de colisión es despreciable.

## Qué la invalidaría

- Si la distribución de features es tan dispersa que los buckets quedan vacíos (todo colisiona
  en el bucket 0). Test: medir tamaño medio de bucket con datos reales.
- Si el coste de construir hiperplanos supera el ahorro. Con `n < 1000`, no vale la pena.

## Umbral de activación

Implementar cuando `concept_count() > 5000` de forma sostenida. Antes de eso, O(n²) es más
simple y suficientemente rápido.
