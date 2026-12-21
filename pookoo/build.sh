#!/usr/bin/env bash
# Builds the Pookoo engine as a static Emscripten library.
# Output: pookoo/build/libpookoo.a (plus the generated src/shader_sources.hpp)
#
# Usage:
#   ./pookoo/build.sh          release build
#   ./pookoo/build.sh --dev    debug build with assertions
#
# Requirements: Emscripten 4.0.10+ with the emdawnwebgpu port (tested with 6.0.3).

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKSPACE="$(cd "$ROOT/.." && pwd)"
BUILD="$ROOT/build"

DEV=0
if [[ "${1:-}" == "--dev" ]]; then DEV=1; fi

mkdir -p "$WORKSPACE/.emcache" "$BUILD/obj"

echo "==> Embedding WGSL shaders"
python3 "$ROOT/scripts/embed_shaders.py"

OPT_FLAGS=(-O3 -DNDEBUG -flto)
EXTRA_FLAGS=()
if [[ "$DEV" == "1" ]]; then
  OPT_FLAGS=(-O1 -g)
  EXTRA_FLAGS=(-sASSERTIONS=2 -sSAFE_HEAP=1)
fi

SOURCES=(
  src/core/geometry.cpp
  src/scene/scene.cpp
  src/material/material.cpp
  src/platform/canvas2d.cpp
  src/render/renderer.cpp
  src/render/renderer_pipelines.cpp
  src/render/renderer_resources.cpp
  src/render/renderer_targets.cpp
  src/render/renderer_environment.cpp
  src/render/renderer_clouds.cpp
  src/render/renderer_frame.cpp
  src/runtime/engine.cpp
)

OBJECTS=()
for source in "${SOURCES[@]}"; do
  object="$BUILD/obj/$(basename "${source%.cpp}").o"
  echo "==> Compiling $source"
  EM_CACHE="$WORKSPACE/.emcache" em++ \
    --use-port=emdawnwebgpu \
    -lembind \
    -std=c++20 \
    "${OPT_FLAGS[@]}" \
    "${EXTRA_FLAGS[@]}" \
    -I"$ROOT/include" \
    -I"$ROOT/src" \
    -c "$ROOT/$source" \
    -o "$object"
  OBJECTS+=("$object")
done

echo "==> Archiving pookoo/build/libpookoo.a"
rm -f "$BUILD/libpookoo.a"
EM_CACHE="$WORKSPACE/.emcache" emar rcs "$BUILD/libpookoo.a" "${OBJECTS[@]}"

echo "==> Built pookoo/build/libpookoo.a ($(du -h "$BUILD/libpookoo.a" | cut -f1))"
