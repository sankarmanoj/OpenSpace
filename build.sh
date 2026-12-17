#!/usr/bin/env bash
# LEGACY: builds the earlier Aether Drift C++/WASM prototype to web/aether/space.js + space.wasm.
# The Pookoo engine and the Long Ascent: Meridian Launch Complex demo are pure
# WebGPU/JavaScript + WGSL in web/ and need no build.
#
# Usage:
#   ./build.sh            release build (default)
#   ./build.sh --dev      unoptimized build with runtime assertions for debugging
#
# Requirements: Emscripten 4.0.10+ (tested with 6.0.3). The first build downloads
# Dawn's emdawnwebgpu port into ./.emcache.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

DEV=0
if [[ "${1:-}" == "--dev" ]]; then DEV=1; fi

mkdir -p "$ROOT/web" "$ROOT/.emcache"

echo "==> Embedding WGSL shaders"
python3 tools/embed_shaders.py

EXPORTS='_main,_aether_get_time,_aether_get_fps,_aether_get_speed,_aether_get_loop_length,_aether_get_act,_aether_is_paused,_aether_toggle_pause,_aether_set_paused,_aether_seek,_aether_restart,_aether_set_speed,_aether_look,_aether_resize'
RUNTIME_METHODS='ccall,cwrap,UTF8ToString'

OPT_FLAGS=(-O3 -DNDEBUG -flto)
EXTRA_FLAGS=()
if [[ "$DEV" == "1" ]]; then
  OPT_FLAGS=(-O1 -g)
  EXTRA_FLAGS=(-sASSERTIONS=2 -sSAFE_HEAP=1)
fi

echo "==> Compiling C++ -> WebAssembly (WebGPU via emdawnwebgpu)"
EM_CACHE="$ROOT/.emcache" em++ \
  -std=c++20 \
  "${OPT_FLAGS[@]}" \
  "${EXTRA_FLAGS[@]}" \
  --use-port=emdawnwebgpu \
  -sMODULARIZE=1 \
  -sEXPORT_NAME=createSpaceModule \
  -sEXPORTED_FUNCTIONS="$EXPORTS" \
  -sEXPORTED_RUNTIME_METHODS="$RUNTIME_METHODS" \
  -sENVIRONMENT=web \
  -sALLOW_MEMORY_GROWTH=1 \
  -sINITIAL_MEMORY=134217728 \
  -sSTACK_SIZE=2097152 \
  -sFILESYSTEM=0 \
  "$ROOT/src/main.cpp" \
  -o "$ROOT/web/aether/space.js"

echo "==> Built web/aether/space.js ($(du -h web/aether/space.js | cut -f1)) + space.wasm ($(du -h web/aether/space.wasm | cut -f1))"
