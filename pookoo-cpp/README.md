# Pookoo C++ — the Long Ascent engine and game

This folder is a C++20 port of the Pookoo WebGPU engine and of the Long Ascent:
Meridian Launch Complex and Rocket Pod in Orbit scenes. Everything that runs the
game — renderer, scenes, procedural geometry, materials, procedural textures, the
Meridian world, the orbit pod and planet, flight simulation, camera rig, HUD
updates, input handling and the page lifecycle — is C++ compiled to WebAssembly
with Emscripten. The browser page only loads the generated wasm module
(Emscripten's loader JS) plus the existing HTML/CSS shell. The orbit scene reads
three credited Earth maps from `web/assets/earth/` via canvases prepared by the
page preload script; those are the only external image assets.

```text
pookoo-cpp/
  include/pookoo/          engine public headers
    math.hpp               vectors, mat4, quaternions, colour, PRNG and noise
    geometry.hpp           primitives and MeshBuilder
    scene.hpp              Node / Mesh / camera / Sky / Scene / FxSystem
    material.hpp           Material, texture assets, procedural Canvas2D textures
    canvas2d.hpp           browser Canvas2D wrapper used by texture/HUD code
    renderer.hpp           WebGPU HDR forward renderer and frame graph
    engine.hpp             quality presets, sizing, lifecycle and frame loop
  src/                     engine implementation + generated shader embedding
  shaders/                 WGSL sources (the same engine shaders)
  scripts/embed_shaders.py resolves //#include and emits src/shader_sources.hpp
  game/include/longascent/ game headers
    meridian.hpp           Meridian Launch Complex world handles/constants
    orbit.hpp              Rocket Pod in Orbit world handles, altitude and presets
    flight.hpp             rocket flight controller, HUD data and navball
  game/src/                game implementation
    meridian.cpp           procedural world: terrain, pad, rocket, tower, buildings,
                           signage, vegetation, particles, planet and camera presets
    orbit.cpp              low-orbit scene: real-imagery Earth material setup, spinning
                           globe, procedural RP-01 pod, lighting/cameras and the
                           manual orbit controller (SAS, engine, RCS, time warp)
    flight.cpp             flight dynamics, staging, SAS/RCS, ballistic apex, events,
                           navball drawing
    app.cpp                main(), boot, scene switching, Earth-map boot wait, DOM/HUD,
                           camera rig, input, space-profile chart and test facade
  tests/geometry_audit.cpp primitive winding/normal regression audit
  build.sh                 Emscripten build
```

## Build

Requires Emscripten 4.0.10+ with the `emdawnwebgpu` port (tested with 6.0.3).

```bash
./pookoo-cpp/build.sh          # release
./pookoo-cpp/build.sh --dev    # debug assertions / safe heap
./serve.sh 8080                # serve web/ and open http://localhost:8080/
```

Output: `web/wasm/long-ascent.js` + `web/wasm/long-ascent.wasm`. The page's
`web/index.html` loads that module at the end of the body; the module's `main()`
boots the engine, builds the game and drives the engine frame loop.

The first build downloads the emdawnwebgpu port into the repository's `.emcache/`.

## Test

The page-level interaction suites live in `tools/` and run against the running
wasm page over the Chrome DevTools Protocol:

```bash
./serve.sh 8080 &
node tools/long_ascent_e2e.mjs http://127.0.0.1:8080/   # explore-mode UI / camera checks
node tools/orbit_e2e.mjs http://127.0.0.1:8080/         # orbit scene switch, cameras, control, deep link
node tools/launch_e2e.mjs http://127.0.0.1:8080/        # launch, flight, staging, ascent
node tools/geometry_audit.mjs                           # native C++ geometry audit
```

The window hook exposes a facade over the live C++ state (engine telemetry,
camera, scene time/sky/camera/userData mirrors, flight state and the same
`setPreset`/`setScene`/`setQuality`/`startFlight` helpers as the original shell) so the
tests can drive the wasm game without any JavaScript game code.

## Design

The C++ port mirrors the original engine layout:

| Layer | Files | Responsibility |
| --- | --- | --- |
| Lifecycle | `engine.hpp/.cpp` | adapter/device/surface setup, quality presets, DPR and pixel budgets, canvas sizing, `requestAnimationFrame`-driven main loop, pause/time scale, fps telemetry, device loss |
| Renderer | `renderer.hpp/.cpp` | WGSL module compile, pipeline and bind-group layouts, mesh/texture upload, startup 3D cloud-noise generation, sky/IBL bake, fitted shadow map, volumetric cloud pass, bloom, full frame graph |
| Scene | `scene.hpp/.cpp` | scene graph, camera, sky, fog, point lights, particle systems, post settings |
| Geometry | `geometry.hpp/.cpp` | procedural primitives and merging `MeshBuilder` |
| Materials | `material.hpp/.cpp` | PBR/foliage/terrain/pad/water/flame/planet materials and procedural texture assets |
| Authoring | `canvas2d.hpp/.cpp` | Canvas2D bridge used by C++ texture/HUD generators |
| Game | `game/src/*.cpp` | Meridian world, Rocket Pod in Orbit, rocket flight simulation and the application/UI shell |

Shaders are embedded at build time; there is no runtime fetch of WGSL. Texture
authoring (signage, wordmarks, grass cards, turf, planet maps, navball
background) is C++ drawing into a browser Canvas2D and reading the pixels back.

The frame graph is: fitted sun shadow map → HDR opaque pass with the clear sky
and a linear-view-depth MRT → resolve the opaque HDR colour → volumetric cloud
ray march against the resolved distance → transparent decals and soft particles
→ bloom downsample chain → composite (exposure, bloom, flare, ACES, grade,
vignette, grain, sRGB) to the swap chain. Opaque and transparent work are
submitted separately so the resolved depth texture is never sampled while bound
as a render target.

The cloud pass lives in `shaders/cloud.wgsl`. It reads the opaque colour and
view distance, intersects a world-space slab at `Sky::cloudAltitude` with
thickness `Sky::cloudThickness`, and marches up to 64 adaptive, jittered steps.
The density field is sampled from a 64³ `rgba8unorm` volume generated by
`Renderer::createCloudNoise()`: R is a warped tileable fBm body, G and B are
inverted Worley billows at two scales and A is a fine fBm channel. A wind
drift (`Sky::cloudSpeed`), large-scale weather coverage and
`Sky::cloudOffset` world placement control where banks sit; `Sky::cloudCoverage`
and `Sky::cloudDensity` control how much of the sky is filled. The direct sky
shader uses `skyRadianceClear()` (no painted clouds); the IBL bake still uses
the cheaper painted-cloud approximation so reflections stay plausible.
