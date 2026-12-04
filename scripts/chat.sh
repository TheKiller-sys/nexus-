#!/usr/bin/env bash
# Conversación rápida con NEXUS desde la línea de comandos.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

CLI=""
for candidate in \
    "$ROOT/build/nexus_cli" \
    "$ROOT/build/Release/nexus_cli.exe" \
    "$ROOT/build/Debug/nexus_cli.exe" \
    "$ROOT/build/nexus_cli.exe"; do
    if [ -x "$candidate" ]; then
        CLI="$candidate"
        break
    fi
done

if [ -z "$CLI" ]; then
    echo "error: nexus_cli no encontrado — ejecuta ./scripts/build.sh" >&2
    exit 1
fi

CONFIG="$ROOT/configuration/nexus.conf"
if [ -f "$CONFIG" ]; then
    exec "$CLI" --config "$CONFIG" chat
fi
exec "$CLI" chat
