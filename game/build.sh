#!/usr/bin/env bash
# Builds the Long Ascent game and links it against the Pookoo engine.
# Output: web/wasm/long-ascent.js + web/wasm/long-ascent.wasm
#
# Usage:
#   ./game/build.sh            release build
#   ./game/build.sh --dev      debug build with assertions
#
# Requirements: Emscripten 4.0.10+ with the emdawnwebgpu port (tested with 6.0.3).

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKSPACE="$(cd "$ROOT/.." && pwd)"
OUT_DIR="$WORKSPACE/web/wasm"
PORT="$WORKSPACE/pookoo/build/libpookoo.a"

DEV=0
if [[ "${1:-}" == "--dev" ]]; then DEV=1; fi

mkdir -p "$WORKSPACE/.emcache" "$OUT_DIR"

if [[ "$DEV" == "1" ]]; then
  "$WORKSPACE/pookoo/build.sh" --dev
else
  "$WORKSPACE/pookoo/build.sh"
fi

OPT_FLAGS=(-O3 -DNDEBUG -flto)
EXTRA_FLAGS=()
if [[ "$DEV" == "1" ]]; then
  OPT_FLAGS=(-O1 -g)
  EXTRA_FLAGS=(-sASSERTIONS=2 -sSAFE_HEAP=1)
fi

SOURCES=()
while IFS= read -r source; do
  SOURCES+=("$source")
done < <(find "$ROOT/src" -name '*.cpp' | sort)

echo "==> Compiling and linking Long Ascent"
EM_CACHE="$WORKSPACE/.emcache" em++ \
  --use-port=emdawnwebgpu \
  -lembind \
  -std=c++20 \
  "${OPT_FLAGS[@]}" \
  "${EXTRA_FLAGS[@]}" \
  -I"$WORKSPACE/pookoo/include" \
  -I"$ROOT/include" \
  -I"$ROOT/src" \
  "${SOURCES[@]}" \
  "$PORT" \
  -o "$OUT_DIR/long-ascent.js" \
  -sENVIRONMENT=web \
  -sALLOW_MEMORY_GROWTH=1 \
  -sINITIAL_MEMORY=268435456 \
  -sSTACK_SIZE=2097152 \
  -sFILESYSTEM=0

echo "==> Built web/wasm/long-ascent.js ($(du -h "$OUT_DIR/long-ascent.js" | cut -f1)) + long-ascent.wasm ($(du -h "$OUT_DIR/long-ascent.wasm" | cut -f1))"
