# Long Ascent — game

The Long Ascent game code, built on the [Pookoo engine](../pookoo/). All game
logic, scenes, objects, flight simulation, camera/input handling and the
visible HUD are C++20 compiled to WebAssembly. The page contains only a
WebGPU canvas, font declarations, credited Earth-map preloads and the generated
Emscripten loader; no game JavaScript is loaded at runtime and there is no DOM
HUD, HTML button or CSS UI skin.

## Layout

```text
game/
  include/game/
    core/                 Object, GameScene, CameraPreset, world constants
    common/               shared procedural helpers (PartMap)
    objects/              one folder per object type:
                          rocket, nerid_planet, rocket_pod, orbit_map, terrain,
                          launch_pad, service_tower, hangar, tank_farm,
                          water_tower, lightning_protection, floodlight_mast,
                          ground_support, vegetation
    scenes/meridian/      MeridianScene, materials, textures and scene effects
    scenes/orbit/         OrbitScene, OrbitPodController, orbit display state
    flight/               RocketFlight, flight events/HUD data, navball
    ui/                   HUD API, application shell, input and debug hook
  src/                    C++ implementations mirroring the include tree
  build.sh                builds the engine if needed, then links the game
```

Every scene entity derives from `game::Object`, which extends the engine's
`pookoo::Node`. `game::GameScene` owns its objects through
`createObject<T>(...)`; the engine scene graph remains non-owning. The two
concrete scenes are `MeridianScene` and `OrbitScene`. `MeridianScene` owns the
`Rocket`, `NeridPlanet`, launch-complex objects, effects and the `RocketFlight`
controller. Its hidden high-altitude globe uses the same shared Earth maps,
material recipe and tilt/spin rig as orbit. `OrbitScene` owns the Earth
(`NeridPlanet` with the satellite-map material), the `RocketPod`, the
`OrbitMap` overlay and the orbital controller.

Shared procedural construction uses `game::PartMap` rather than per-scene
copies. Meridian materials/textures/effects live under
`scenes/meridian/{materials,textures,effects}`. The Earth texture/material
helpers live under `scenes/orbit/{materials,textures}` but are shared with
Meridian's high-altitude globe; their texture set is cached for the page.

## Orbit map

Both scenes include the orbit map:

- The sixth orbit camera tab (**Map**, key **6**) frames the complete orbital
  ellipse around Earth.
- While piloting, the **Orbit map** button in the HUD (or **M**) toggles the
  same view without leaving manual control; **M** again restores the close-up
  pilot camera.
- The Meridian launch complex has an **Orbit map** key in the explore dock and
  in the flight HUD at every stage (also **M** and **6**). It projects the live
  ascent state with the same `OrbitDisplay` ellipse, apsides and craft icon
  (`AS-07`), including before ignition, while staging and above the 100 km
  hand-off. The map is a camera view: the flight simulation keeps running and
  the previous camera, preset and controls return when it closes.
- `game::OrbitMap` is a type-folder `Object` that draws a luminous orbit ellipse
  through the pod plus billboard `RP-01`, `APOAPSIS` and `PERIAPSIS` labels and
  an RP-01 craft icon that rotates with the pod's attitude. The controller
  exposes a small `OrbitDisplay` snapshot (radius, eccentricity, semi-major axis,
  apsis radii, periapsis angle and nose direction) for the visualization. The
  map switches the camera to a wide depth range and uses its own far plane so
  the full globe and orbit fit; the map camera is panned right so the left apsis
  label clears the scene card.
- `RocketFlight::orbitDisplay()` builds the same snapshot from the launch
  flight state. `MeridianScene` owns its own `OrbitMap` instance (with a launch
  vehicle icon and `AS-07` label) and saves/restores the local sky, fog,
  environment and planet visibility around the map view. While the map is open
  the scene keeps the scaled planet, wide depth range and space backdrop even
  when the launch flight crosses the 6 km hand-off.
- While the map is open the planet's key light follows the viewing hemisphere,
  and map-mode planet shading softens ocean glints and cloud cover. This keeps
  the Earth coloured from every map camera angle; closing restores the scene's
  original sun direction, direct intensity and planet material state.

## Build

Requires Emscripten 4.0.10+ with the `emdawnwebgpu` port and the engine's build
requirements (see [`../pookoo/README.md`](../pookoo/README.md)).

```bash
./game/build.sh            # release; builds pookoo first, then game
./game/build.sh --dev      # debug assertions / safe heap
```

Output: `web/wasm/long-ascent.js` + `web/wasm/long-ascent.wasm`. The game build
finds every `.cpp` under `game/src` automatically, compiles the game, and links
`pookoo/build/libpookoo.a`. The page in `web/index.html` loads the generated
module at the end of the body and versions the loader/WASM URLs per page load,
so a plain reload picks up a fresh build instead of cached bytes. The page waits
for the HUD fonts before injecting the module and preloads the three shared
Earth maps before either scene is built.

## Tests

From the repository root, with a server on port 8081:

```bash
./serve.sh 8081 &
node tools/hud_e2e.mjs http://127.0.0.1:8081/           # engine HUD actions and hit regions
node tools/long_ascent_e2e.mjs http://127.0.0.1:8081/   # camera, pause, hide, quality, input
node tools/orbit_e2e.mjs http://127.0.0.1:8081/         # orbit, map, control, deep link
node tools/launch_e2e.mjs http://127.0.0.1:8081/        # launch, flight, staging, result
node tools/geometry_audit.mjs                           # native geometry audit
```

The window hook exposes a facade over live C++ state (engine telemetry, camera,
scene time/sky/camera/userData mirrors, flight state, orbit state including the
`mapView` flag, `getUiState()`, the painted `hudButtons()` hit regions, and
`setPreset`/`setScene`/`setQuality`/`startFlight`/`startOrbit` helpers) so the
tests can drive the game without any JavaScript game code.
