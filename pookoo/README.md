# Pookoo

Pookoo is the C++20 WebGPU engine behind **Long Ascent**. It is a small,
dependency-free static library compiled to WebAssembly with Emscripten and the
`emdawnwebgpu` port. The game itself lives one level up in [`../game/`](../game/);
nothing in this folder depends on game code.

Pookoo supplies the scene graph, procedural geometry, materials and Canvas2D
textures, the HDR forward renderer (shadows, IBL, volumetric clouds, bloom,
composite, and a final in-engine UI overlay), the camera/sky/fog/particle
contract, the engine lifecycle and the browser event loop. WGSL shaders are
embedded into the library at build time. The Long Ascent page contains a WebGPU
canvas, font declarations, Earth-map preloads and the Emscripten loader; it does
not contain a DOM HUD.

## Layout

```text
pookoo/
  include/pookoo/           public headers: math, geometry, scene, material,
                            canvas2d, renderer, engine
  src/core/geometry.cpp     procedural primitives and MeshBuilder
  src/scene/scene.cpp       scene graph, camera, lights, sky, FX systems
  src/material/material.cpp materials, procedural textures, text decals
  src/platform/canvas2d.cpp browser Canvas2D bridge
  src/render/               renderer facade, internal state, pipelines,
                            resources/upload, targets, environment bake,
                            clouds and frame submission
  src/runtime/engine.cpp    adapter/device/surface, quality, sizing, loop
  src/shader_sources.hpp    generated shader embedding
  shaders/                  WGSL sources
  scripts/embed_shaders.py  resolves //#include into shader_sources.hpp
  tests/geometry_audit.cpp  primitive winding/normal regression audit
  build.sh                  builds pookoo/build/libpookoo.a
```

## Build

Requires Emscripten 4.0.10+ with the `emdawnwebgpu` port (tested with 6.0.3).

```bash
./pookoo/build.sh          # release static library: pookoo/build/libpookoo.a
./pookoo/build.sh --dev    # debug assertions / safe heap
```

The first build downloads the emdawnwebgpu port into the repository's
`.emcache/`. The game build invokes this script automatically and links the
archive into `web/wasm/long-ascent.{js,wasm}`.

## Modules

| Layer | Files | Responsibility |
| --- | --- | --- |
| Math and noise | `include/pookoo/math.hpp` | Column-major `mat4`, quaternion helpers, projectors, normals, colour conversion, seeded RNG, value noise and fBm. |
| Geometry | `src/core/geometry.cpp` | Box, quad, plane, lathe, cylinder, sphere, curved decal, swept tube, catenary, beams and the merging `MeshBuilder`. |
| Scene | `src/scene/scene.cpp` | `Scene`, `Node`, `Mesh`, `PerspectiveCamera`, `Sky`, point lights, fog, post settings and particle systems. |
| Materials | `src/material/material.cpp` | PBR/foliage/terrain/pad/water/flame/plume/planet/atmosphere definitions, texture assets, Canvas2D procedural textures, text decals and signs. |
| Platform | `src/platform/canvas2d.cpp` | Browser Canvas2D wrapper used by C++ texture generation and the in-engine HUD painter. |
| Renderer | `src/render/renderer*.cpp` | WGSL module compilation, pipeline/bind-group layouts, mesh and texture upload, environment bake, fitted shadows, cloud pass, bloom, frame submission, quality-dependent shadow sizes and the final WebGPU UI overlay. |
| Runtime | `src/runtime/engine.cpp` | Emscripten lifecycle, WebGPU adapter/device/surface, DPR and pixel budgets, sizing, `requestAnimationFrame` loop, pause/time scale and telemetry. |
| Shaders | `shaders/*.wgsl` | Clear sky and star field, sky-model IBL source/filter, shadow depth, PBR/foliage/terrain/pad/water/flame/plume/planet/atmosphere materials, volumetric clouds, soft particles, bloom and composite. |

## Renderer notes

The frame graph is: fitted sun shadow map → HDR opaque pass (procedural sky plus
opaque geometry) with a linear-view-depth MRT → resolve the opaque HDR colour →
volumetric cloud ray march against the resolved distance → transparent decals,
additive engine plumes and soft particles → bloom downsample chain → composite
(exposure, bloom, flare, ACES, grade, vignette, grain, sRGB) → engine-painted UI
overlay. Opaque and transparent work are submitted separately so resolved depth
is never sampled while bound as a render target. `Renderer::setUiImage(rgba,
width, height)` uploads the game's display-referred RGBA8 HUD bitmap and
`Renderer::setUiVisible(bool)` toggles it; the overlay shader samples that
texture full-screen with straight-alpha blending. The game page never adds DOM
controls over the canvas.

The canvas and swap chain follow the display's native pixel density (with a
16 MP / 8192 px safety cap), and the composite plus UI overlay are submitted at
that resolution. The quality presets cap the internal 3D scene target, bloom
and shadow work separately, so engine-painted text is not upscaled on HiDPI
screens.

Materials are selected by shader name and share one bind-group layout. The
additive `plume` shader used by vacuum engines is distinct from the atmospheric
`flame` shader: it fades the exhaust at the silhouette and along the flow with
low-frequency turbulence instead of high-frequency flicker. The clear-sky ray
is reconstructed from the projection and view rotation only, making the
procedural star field translation-invariant while a camera tracks an
altitude-changing craft.

WGSL files can include each other with `//#include "file.wgsl"`.
`scripts/embed_shaders.py` resolves and deduplicates includes at build time and
emits `src/shader_sources.hpp`.

## Tests

From the repository root:

```bash
node tools/geometry_audit.mjs
```

The game-level browser suites are documented in [`../game/README.md`](../game/README.md).
