#!/usr/bin/env bash
# Construye NEXUS Alpha desde cero.
# Uso: ./scripts/build.sh [Release|Debug] [--python]

set -euo pipefail

BUILD_TYPE="${1:-Release}"
shift || true

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="$ROOT/build"

echo "== NEXUS build ($BUILD_TYPE) =="
echo "raíz: $ROOT"

if ! command -v cmake >/dev/null 2>&1; then
    echo "error: cmake no está instalado" >&2
    exit 1
fi

PYTHON_FLAG="OFF"
for arg in "$@"; do
    if [ "$arg" = "--python" ]; then PYTHON_FLAG="ON"; fi
done

cmake -S "$ROOT" -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    -DNEXUS_BUILD_TESTS=ON \
    -DNEXUS_BUILD_PYTHON="$PYTHON_FLAG"

cmake --build "$BUILD_DIR" --parallel

echo
echo "== binarios =="
find "$BUILD_DIR" -maxdepth 2 -type f \( -name "nexus_cli*" -o -name "nexus_tests*" \)

echo
echo "Ejecuta los tests con: ./scripts/test.sh"
