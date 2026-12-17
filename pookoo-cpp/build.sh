#!/usr/bin/env bash
# Builds the C++ Pookoo engine + Long Ascent game to WebAssembly (WebGPU via emdawnwebgpu).
# Output: web/wasm/long-ascent.js + web/wasm/long-ascent.wasm
#
# Usage:
#   ./pookoo-cpp/build.sh          release build
#   ./pookoo-cpp/build.sh --dev    debug build with assertions
#
# Requirements: Emscripten 4.0.10+ with the emdawnwebgpu port (tested with 6.0.3).
# The first build downloads the port into <repo>/.emcache.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKSPACE="$(cd "$ROOT/.." && pwd)"
OUT_DIR="$WORKSPACE/web/wasm"

DEV=0
if [[ "${1:-}" == "--dev" ]]; then DEV=1; fi

mkdir -p "$WORKSPACE/.emcache" "$OUT_DIR"

echo "==> Embedding WGSL shaders"
python3 "$ROOT/scripts/embed_shaders.py"

OPT_FLAGS=(-O3 -DNDEBUG -flto)
EXTRA_FLAGS=()
if [[ "$DEV" == "1" ]]; then
  OPT_FLAGS=(-O1 -g)
  EXTRA_FLAGS=(-sASSERTIONS=2 -sSAFE_HEAP=1)
fi

echo "==> Compiling C++ -> WebAssembly"
EM_CACHE="$WORKSPACE/.emcache" em++ \
  --use-port=emdawnwebgpu \
  -lembind \
  -std=c++20 \
  "${OPT_FLAGS[@]}" \
  "${EXTRA_FLAGS[@]}" \
  -I"$ROOT/include" \
  -I"$ROOT/game/include" \
  -I"$ROOT/src" \
  "$ROOT/src/geometry.cpp" \
  "$ROOT/src/scene.cpp" \
  "$ROOT/src/material.cpp" \
  "$ROOT/src/canvas2d.cpp" \
  "$ROOT/src/renderer.cpp" \
  "$ROOT/src/engine.cpp" \
  "$ROOT/game/src/meridian.cpp" \
  "$ROOT/game/src/orbit.cpp" \
  "$ROOT/game/src/flight.cpp" \
  "$ROOT/game/src/app.cpp" \
  -o "$OUT_DIR/long-ascent.js" \
  -sENVIRONMENT=web \
  -sALLOW_MEMORY_GROWTH=1 \
  -sINITIAL_MEMORY=268435456 \
  -sSTACK_SIZE=2097152 \
  -sFILESYSTEM=0

echo "==> Built web/wasm/long-ascent.js ($(du -h "$OUT_DIR/long-ascent.js" | cut -f1)) + long-ascent.wasm ($(du -h "$OUT_DIR/long-ascent.wasm" | cut -f1))"
