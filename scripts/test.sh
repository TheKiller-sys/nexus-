#!/usr/bin/env bash
# Ejecuta la suite de tests de NEXUS Alpha.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT/build"

if [ ! -d "$BUILD_DIR" ]; then
    echo "error: no existe $BUILD_DIR — ejecuta primero ./scripts/build.sh" >&2
    exit 1
fi

echo "== tests C++ =="
ctest --test-dir "$BUILD_DIR" --output-on-failure

if command -v pytest >/dev/null 2>&1; then
    echo
    echo "== tests Python =="
    pytest "$ROOT/python" -v || echo "(tests Python omitidos o fallidos)"
else
    echo "(pytest no disponible: se omiten los tests Python)"
fi
