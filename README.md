# Long Ascent

**Meridian Launch Complex and Rocket Pod in Orbit — two real-time 3D scenes for Long Ascent, built on the Pookoo engine.**

Long Ascent is a cooperative space-program game in development; this repository contains two playable 3D environments. **Meridian Launch Complex** holds the 91-metre Long Ascent 07 heavy-lift rocket on Pad 01 — an orange core stage and white boosters beside a grey lattice service tower, swing arms, lightning masts, tank farm, integration hall, grassy headlands and offshore islands in clear morning light over the Nerid coast. The launch is playable: enter flight control and fly a manual, KSP-style ascent with throttle, attitude control, SAS modes, staging and a navball to the 100 km space line.

**Rocket Pod in Orbit** is the second scene: a crewed RP-01 pod above a satellite-textured Earth, with a ceramic command capsule, gold-foil service module, solar wings and a single vacuum engine. Real NASA Blue Marble and Black Marble imagery turns beneath it while weather drifts across the day side and city lights appear beyond the terminator. The pod is flyable: click **Pilot RP-01** to use RCS attitude and translation, SAS modes, a throttleable main engine, an orbit-data HUD and time warp to raise the orbit, coast an elliptical transfer and reset to a circular orbit. A KSP-style full-orbit map — the **Map** camera key, or **M** while piloting — plots the complete orbit with apoapsis, periapsis and RP-01 markers. The same map view is available from the Meridian pad, every launch stage and the coast: press **M** or the **Orbit map** key without pausing or leaving the flight. It projects the live ascent state as a two-body ellipse with apoapsis, periapsis and an AS-07 marker.

The demo runs on **Pookoo**, a compact, dependency-free C++20 game engine built directly on WebGPU and WGSL and compiled to WebAssembly. It focuses on the things that make real-time scenes feel photographic: HDR lighting, image-based reflections, soft sun shadows, a physically based material pipeline, atmospheric perspective and a filmic lens. All geometry, signage, clouds and particles in both scenes are generated at runtime; the shared three Earth maps are the only external image assets (see [Earth imagery credits](#earth-imagery-credits)). Long Ascent is the game; Pookoo is the engine, and both — renderer, scenes, flight simulation and page shell — are implemented in C++ in the [Pookoo engine](pookoo/) and the [Long Ascent game](game/).

![Long Ascent — Meridian Launch Complex](docs/long-ascent-hero.jpg)

## Run it

```bash
./serve.sh                 # http://localhost:8081
# ./serve.sh 8082          # or choose another port
```

Open the URL in a current WebGPU-capable browser (Chrome, Edge, or a recent Safari/Firefox with WebGPU and hardware acceleration enabled). `web/` is a complete static application with the prebuilt WASM module, so there is no npm install and no build needed just to run it. WebGPU requires a secure context, so use `http://localhost`, not a `file://` URL.

To rebuild the engine and game from the C++ sources:

```bash
./pookoo/build.sh         # engine static library (Emscripten + emdawnwebgpu port)
./game/build.sh           # game + web/wasm (runs the engine build automatically)
```

The first build downloads the emdawnwebgpu port into the repository's `.emcache/`. The page versions the generated loader and WASM per load, so a normal reload picks up a rebuild rather than cached bytes.

The interface starts in **Hero** view of Meridian Launch Complex with the camera drifting slowly. Every visible control is painted by the game engine into the WebGPU frame; the page itself contains only the canvas, font declarations, Earth-map preloads and the Emscripten loader. Use the in-engine scene keys, camera dock and top control rack to choose cameras, change quality, hold the scene clock or hide the interface. To launch, click **Launch Long Ascent 07** on the mission plate and press **Space** to ignite stage 1 — see [Manual launch](#manual-launch). To jump straight into the second scene, use the **Meridian | Orbit** key or open `http://localhost:8081/?scene=orbit`; see [Rocket Pod in Orbit](#rocket-pod-in-orbit). Both scenes run at 60 fps at 1920×1200 on the High preset at 1× device pixel ratio on an Apple M3 Pro in headless Chrome.

### In-engine instrument interface

The page is not a web interface. `web/index.html` is a bare WebGPU canvas,
font declarations, the Earth-map preload and the module loader; there is no DOM
HUD, no HTML button, no CSS skin and no UI JavaScript runtime. Every panel,
Nixie tube, knob, meter, dialog and hit region is drawn in C++ by the
`game::Hud` library and composited by Pookoo's final WebGPU overlay pass.

The HUD is deliberately minimal: small, translucent dark plates with hairline
edges, ivory keys and knobs, warm Nixie numerals and orange for the primary
action; blue identifies orbital control and red marks abort or failure. The
plates are sized to their content and the lower centre of the frame stays
clear, so the 3D scene remains the subject. Instrument type is sized to be
read at arm's length: a readout cell puts its label beside the value on one
centre line, and the orange stage key fills its column instead of floating in
padding.

- **Explore plate** — a compact translucent mission plate with a range clock,
  tuner scale, annunciator badge, briefing and launch/pilot key.
- **Top control rack** — a compact rack with scene keys, a green tuning-eye signal window, camera
  drift, graphics knob, pause, fullscreen and hide; in flight/orbit it reduces
  to the signal lens and the essential hold/hide keys.
- **Flight HUD** — mission clock and phase, a three-row staging rack, a Nixie
  flight-data bank (which becomes a ballistic **trajectory** panel above 70 km)
  and a split lower console: the bottom-left panel carries the rotary throttle,
  analog G meter, orange stage key and SAS/RCS/mode chips, while the
  bottom-right panel carries the silver-bezelled navball with speed above and
  heading/pitch below. The bottom centre stays clear.
  The phase chip reports time warp while flight time is compressed, and the
  flight-data/trajectory header carries a WARP ×1–×100 badge.
- **Orbit HUD** — the same visual language with a blue thrust instrument,
  orbit map and engine keys, and orbital data.
- **Result, events and compact layout** — a full engine-painted event banner,
  a result modal that blocks the underlying controls, and a smaller mobile deck
  with touch-reachable stage, abort, exit and map keys.
- **Background simulation** — when the window loses focus or the page is
  hidden, WebGPU rendering and HUD repainting stop while the engine keeps the
  simulation advancing through a background pump; focus returns drawing on the
  current state.
- **Crisp at any density** — the HUD bitmap is painted at the canvas's native
  device-pixel resolution (with safety caps for extreme displays), so its text
  is not a CSS-sized texture upscaled on Retina or HiDPI screens.

The HUD owns its own hit regions: pointer, wheel, keyboard and touch are routed
through `game/src/ui/app.cpp` into engine actions, and the paint pass records
which button was clicked. No browser-side UI bindings remain. Read the
architecture, material rules, component list and research notes in
[docs/hud.md](docs/hud.md); capture review images live in [docs/ui/](docs/ui/).

![In-engine flight HUD](docs/ui/flight.png)

*Flight HUD — compact translucent plates, Nixie telemetry, rotary throttle,
navball, analog G meter and staging key.*

### Exploring the complex

| Input | Action |
| --- | --- |
| **Drag** on the scene | Orbit the camera around its target; the horizon, sun and reflections stay live |
| **Wheel / trackpad scroll** | Zoom in and out |
| **Double-click** or **R** | Reset the orbit/zoom offsets |
| **1 – 5** or the camera dock keys | Hero · Launch · Tower · Complex · Coast camera framings |
| **A** / Drift key | Toggle the slow cinematic camera drift |
| **Space** / Hold key | Hold or resume scene time (clouds, sea, steam and drift stop) |
| **Q** / Graphics knob | Cycle High → Balanced → Performance → Cinematic |
| **F** | Toggle fullscreen |
| **H** | Hide or restore the interface |

### Manual launch

Click **Launch Long Ascent 07** in the scene card to enter flight control. The camera cuts to the vehicle and the flight HUD appears; the rocket stays held on Pad 01 until you press **Space** for the first stage. The flight keys are the Kerbal Space Program layout:

| Input | Action |
| --- | --- |
| **Space** | Ignite stage 1, then advance the next stage |
| **W / S** | Pitch down / up |
| **A / D** | Yaw left / right |
| **Q / E** | Roll left / right |
| **Shift / Ctrl** (hold) | Throttle up / down |
| **Z / X** | Full throttle / cut throttle |
| **T** | Toggle SAS |
| **F** | Cycle SAS mode: Stability → Prograde → Retrograde → Radial Out → Radial In |
| **R** | Toggle RCS |
| **, / .** | Time warp down / up while coasting: ×1, ×5, ×20, ×100 |
| **M** or the **Orbit map** key | Open or close the projected-ascent map at the pad or any flight stage |
| **Esc** or the Hold key | Hold or resume flight |
| **Backspace** or the **Abort to pad** key | Abort the flight and reset to Pad 01 |
| **Drag / wheel / double-click** | Orbit a full 360° around the vehicle, zoom and recentre the flight camera |
| **H** | Hide or restore the interface |

In explore mode **Space** still holds the scene; in flight mode it is the stage key. **Q**, **A**, **R** and **F** intentionally take over from the explore shortcuts while flying, so use the top-control-rack keys for pause, fullscreen and hiding the interface; graphics quality and camera drift are available again on the pad.

Launch time warp follows the same rules as orbital control: it is available
after liftoff while the main engine is cut, so a coast can be compressed
without skipping a burn. Press **.** / **,** to step through ×5, ×20 and ×100
and back to ×1; ignition, opening the throttle, the 100 km result, a crash or
a pad reset return the flight to real time. The physics keeps its 120 Hz fixed
step during warp — more simulation steps run per rendered frame — so the
trajectory, propellant use and event checks advance deterministically rather
than being approximated. The mission clock, phase chip and data-panel badge
show the active rate.

The **Orbit map** is a view, not a mode switch: opening it at the pad, during
a staged burn or on the 100 km coast leaves the launch simulation running and
restores the previous camera and controls when it closes. Before liftoff the
map frames the vehicle on the planet with no trajectory yet; after liftoff the
luminous ellipse, `APOAPSIS` / `PERIAPSIS` markers and the AS-07 icon are
recomputed from the live flight state every frame. The visualization uses the
same planar radial/prograde frame as the orbit scene's map and is an
instantaneous osculating two-body projection of the launch state, not a
propagated orbital solution or orbital flight model.

The map camera can orbit the whole globe. While the map is open, the key light
follows the viewing hemisphere and map-mode planet shading softens ocean glints
and cloud opacity, so the Earth keeps its geographic colour at every map angle
instead of falling into darkness or blowing out to white. Closing the map
restores the original sky direction, direct intensity and planet material.

The page also supports deep links:

```text
?scene=meridian|orbit                      choose the scene (default: meridian)
?scene=orbit&preset=orbit|limb|pod|planet|terminator
                                           jump straight to an orbit framing
?preset=hero|launch|tower|complex|coast   start on a particular camera
?quality=high|balanced|performance|cinematic
?hud=0                              start with the interface hidden
?auto=0                             start with camera drift off
?paused=1                           start with scene time held
```

The browser console hook `window.__pookoo` exposes a facade over the live C++ engine, active scene, presets, camera helpers and manual-flight state (`flight`, `startFlight`, `resetFlight`, `getFlightState`) for screenshots and tests; `setScene('orbit')` switches scenes from the console, `presets` and `setPreset()` follow the active scene, `setSky()` tunes the live cloud coverage/density/field offset and `setSceneTime()` seeks the scene clock for deterministic frames. See [Testing](#testing).

## Manual launch

Long Ascent 07 is split into three dynamic stage groups — two side boosters, a five-engine core with interstage, and an upper stage with its own vacuum engine. Flight uses a compact point-mass model: stage masses, thrust, specific impulse, propellant depletion, gravity and atmospheric drag all change the trajectory. The rocket is held on the pad until stage 1 ignition and then lifts off under its own thrust.

| Stage | What Space does |
| --- | --- |
| **1** | Ignites all nine first-stage engines and releases the pad |
| **2** | Jettisons both side boosters as falling debris |
| **3** | Separates the core stage, ignites the upper-stage engine and continues on the remaining stack |

The in-engine HUD follows the Kerbal Space Program instrument-cluster layout: a Nixie mission clock and phase at the top-left, a staging stack down the left with per-stage delta-v and propellant, a flight-data bank on the right, and a split lower console pinned to the bottom corners. The bottom-left console holds the rotary throttle, analog G meter, next-stage key and SAS/RCS/mode chips; the bottom-right console holds the bezel-mounted navball (speed above, heading/pitch below, prograde/retrograde markers), leaving the bottom centre clear. Altitude, vertical speed, downrange distance, TWR, mass, max Q, mission time, SAS state and the current SAS mode stay in view; above 70 km the right-hand bank becomes a ballistic-profile trajectory panel with estimated apogee and time to it. Engine plumes are additive, while the exhaust trail and pad cloud are dynamic particle systems.

Above 6 km the flight hands the view over to a KSP-style scaled-space planet. The local Meridian scenery and sea are grouped, fogged into a blue veil and hidden; the shared 600 km Earth globe takes over with the same NASA Blue Marble, Black Marble and cloud maps, day/night lighting, limb haze and tilt/spin orientation as the orbit scene. The real-map globe uses the shader's limb haze rather than the procedural fallback's additive 70 km atmosphere shell. The low cloud deck is real volumetric geometry a couple of kilometres up, so the rocket climbs into and out of it before the hand-off; the local deck then retires with the terrain as the sky turns a deeper blue and fades into the procedural star field. The same 600 km radius drives the flight model's gravity falloff.

At 70 km the right-hand flight-data bank is replaced by an exo-atmospheric trajectory instrument: a ballistic profile chart with the planet limb, atmosphere, 100 km target, current position and estimated apogee, plus altitude, vertical speed, an apogee estimate, time to apogee, engine state and mass. The mission clock, staging stack and split lower control console remain live. The apogee and time-to-apogee readouts are vertical ballistic estimates under the 600 km planet's gravity (assuming engines are cut), not orbital elements.

| | |
| --- | --- |
| ![Powered ascent with the flight HUD](docs/long-ascent-flight.jpg) | ![High-altitude trajectory HUD](docs/long-ascent-altitude.jpg) |
| **Powered ascent** — the engine-drawn flight data bank and control deck over the coast | **High altitude** — the trajectory instrument replaces the flight-data bank at 70 km |

![In-engine flight result dialog](docs/long-ascent-space.jpg)

*Space reached — the engine-painted result dialog holds the flight for review at the 100 km line.*

The current objective is to cross the **100 km space line**, not to enter orbit. Reaching it holds the flight and opens a result card with **Continue flight** and **Return to pad**; a ground contact shows **Vehicle lost**. The launch flight controller includes a fixed-step coast time warp, but not orbital mechanics or RCS translation; the orbit scene below has its own lightweight orbital control model.

## Rocket Pod in Orbit

The second scene is a self-contained low-Earth-orbit diorama. Open it with the **Meridian | Orbit** key in the engine HUD or straight from a link:

```text
http://localhost:8081/?scene=orbit
http://localhost:8081/?scene=orbit&preset=limb
http://localhost:8081/?scene=orbit&preset=pod&hud=0&auto=0&paused=1
```

The pod hangs 40 km above the planet. Outside control mode, drag to orbit the camera, scroll to zoom, and use the **Orbit · Limb · Pod · Planet · Terminator · Map** camera keys (keys **1–6**) for the six framings. The default Orbit framing looks into the sun over the day-lit limb, so the pod is backlit by the real sun and picked out by an earthshine fill. The **Launch** key is hidden in space; **Pilot RP-01** takes its place. The scene keys, graphics knob, drift toggle, hold and hide controls work as they do at Meridian. The pod rolls slowly, the Earth turns beneath it, the weather drifts relative to the surface, the navigation strobe pulses and the terminator carries the Black Marble city lights across the dark side of the globe.

Click **Pilot RP-01** to take manual control. The camera pulls back to a control framing and the orbit HUD replaces the scene card and dock; drag, wheel and double-click still move the camera. While the HUD is up, W/A/S/D/Q/E, Space, T/F, R, the arrow keys, comma/period and Backspace are flight controls rather than view shortcuts; the hold, fullscreen and hide keys remain available, while graphics and camera drift return on leaving control.

| | |
| --- | --- |
| ![The Rocket Pod in Orbit interface](docs/rocket-pod-orbit.jpg) | ![The RP-01 pod backlit above the sunlit limb](docs/rocket-pod-orbit-hero.jpg) |
| **Interface** — the Orbit framing with its scene card and six orbit cameras | **Orbit** — the RP-01 pod backlit by the sun over the day-lit limb |

![Earth from low orbit](docs/rocket-pod-earth.jpg)

*Earth from Low Orbit — Blue Marble land and ocean detail, a separate real cloud layer and the night side beyond the terminator.*

![Terminator pass](docs/rocket-pod-night.jpg)

*Terminator Pass — the pod crossing into the night side, with city lights under broken cloud.*

![Orbit control](docs/rocket-pod-control.jpg)

*Orbit control — SAS holding prograde, the main engine burning, the navball and orbit telemetry live, and time warp set to ×1.*

### Flying RP-01

While the orbit HUD is up, the pod uses the split instrument-cluster layout from the launch flight: bottom-left rotary throttle, thrust gauge and engine key, bottom-right bezel-mounted navball, plus orbit data and engine-painted event banners. The camera still orbits with drag, wheel and double-click, so every angle of the pod remains inspectable during a burn.

| Input | Action |
| --- | --- |
| **Drag / wheel / double-click** | Orbit, zoom and recentre the camera (still live in control mode) |
| **W / S** | Pitch the pod |
| **A / D** | Yaw the pod |
| **Q / E** | Roll the pod |
| **Shift / Ctrl** (hold) | Raise / lower the main-engine throttle |
| **Z / X** | Full throttle / cut throttle |
| **Space** | Ignite or cut the main engine |
| **T** | Toggle SAS |
| **F** | Cycle SAS: Stability → Prograde → Retrograde → Radial Out → Radial In |
| **R** | Toggle RCS; with it on, arrow keys translate along the pod's nose and wing axes |
| **, / .** | Time warp down / up: ×1, ×5, ×20, ×100 |
| **Backspace** | Reset to a circular 40 km orbit with full propellant |
| **Esc** or the Hold key | Hold or resume the orbital simulation |
| **H** | Hide or restore the interface |
| **M** | Toggle the full-orbit map while piloting (also the **Orbit map** key in the HUD) |
| **EXIT ORBIT CONTROL** | Leave manual control and return to the previous orbit camera framing |

The **Map** camera key (key **6**) frames the whole orbital ellipse around Earth; while piloting, **M** or the **Orbit map** key toggles the same view without leaving manual control. The map draws the complete orbit through RP-01, full **APOAPSIS** and **PERIAPSIS** billboard labels, and an RP-01 craft icon that rotates with the pod's attitude. The map is panned clear of the HUD card and keeps a stable full-orbit framing even as burns raise apoapsis. The engine plume was also rebuilt as a soft, view-angle-faded vacuum plume driven by a dedicated additive shader. The star field reconstructs its ray from camera rotation only, and the camera's view rotation is derived from the rig angles rather than from subtracting two ~40 km world positions, so orbital stars stay fixed and smooth as the pod climbs or the camera drifts.

![The full-orbit map](docs/rocket-pod-orbit-map.jpg)

*Orbit Map — the complete orbital ellipse with the RP-01 attitude icon and full APOAPSIS / PERIAPSIS labels.*

The simulation is a simplified planar two-body orbit around the game's 600 km scaled globe, using the same gravity parameter as the launch flight. RP-01's main engine is 10 kN at 340 s, and its 430 kg propellant load gives about 112 m/s of ideal delta-v; the engine adds a blue-white vacuum plume and a matching local light. Burns along the pod's nose change the orbit, the HUD reports altitude, velocity, apoapsis, periapsis, period, mass, propellant and throttle, and the navball carries prograde, retrograde and radial markers. SAS Prograde or Retrograde holds the nose on the burn direction; pressing a movement key briefly overrides the hold and releasing it re-acquires the target. Time warp advances the orbit ×5, ×20 or ×100 while attitude control stays real-time, and igniting the main engine drops it back to ×1. Below 8 km a safety autopilot reboosts to a circular 40 km orbit, propellant depletion cuts the engine, and Backspace resets the flight and refuels. Out-of-plane motion and inclination are not modelled; the orbit, engine and time warp are a gameplay flight model rather than a mission-grade propagator.

What is in the scene:

- **RP-01 crew pod** — a ceramic command capsule with framed crew windows and a docking collar, a white and gold-foil service module, RCS quads, spherical pressurant tanks, flush-fastener rings, textured solar wing pairs, a single vacuum engine with cooling bands, whip antennas and a pulsing navigation strobe. The `ROCKET POD / RP-01` nameplate and the mission badge are opaque / alpha-cutout PBR surfaces instead of blended decals, so the lettering stays attached to the hull at every camera angle. Self-shadowing uses a tightly fitted 4K sun map rather than the launch-complex bounds.
- **Earth** — three credited satellite maps: NASA Blue Marble day (4096×2048, `BlueMarble_ShadedRelief_Bathymetry`), NASA Black Marble night lights (4096×2048, `VIIRS_Black_Marble`) and a separate Solar System Scope cloud layer (2048×1024, CC BY 4.0). The page preloads them into canvases before either scene boots, and both builders share one cached set of wasm `TextureAsset`s. The `planet` shader has a real-imagery path that shades ocean and land differently, blends the moving cloud field, adds a soft day/night terminator, lights city lights only on the night side and draws its own limb haze. For the real-map globe the 70 km additive atmosphere shell is disabled in both scenes so it cannot appear as a second blue disc with a hard seam; the shader's limb haze provides the blue edge. Phones preload half-resolution canvases to keep memory in check, and a failed image load falls back to the procedural globe in both scenes.
- **Lighting** — the real sun now sits in the default orbit framing (and lights the Earth and pod from the same direction), with a cool planet-shine fill, a camera-side earthshine fill, a small warm rim light, a throttle-driven engine light and bloom and ACES filmic tone mapping for the bright day side.
- **Planet geometry** — the shared lathe/sphere generator now produces outward-facing spheres, so Earth renders its near hemisphere with the correct day/night side for the actual sun direction. The additive atmosphere shell is deliberately inverted so it still reads as a halo outside the planet's silhouette. The Earth spin start was re-tuned to put the Mediterranean and North Africa under the pod again.
- **Orbit and attitude** — the planet, cloud layer, pod and flight state share the scene clock. In the default view the pod rolls slowly and Earth turns beneath it; under manual control, Earth's apparent rotation follows the simulated orbital rate, RCS moves the pod's attitude and SAS holds prograde, retrograde or radial targets. The orbit model is planar; only in-plane thrust changes the orbit.

The Earth maps are served locally from `web/assets/earth/`; nothing is fetched from the network at runtime.

## Meridian Launch Complex

| | |
| --- | --- |
| ![Hero, interface hidden](docs/long-ascent-hero-raw.jpg) | ![Launch, low angle](docs/long-ascent-launch.jpg) |
| **Hero** — the full vehicle, Pad 01 and morning light | **Launch** — nine engines above the flame trench |
| ![Tower](docs/long-ascent-tower.jpg) | ![Complex](docs/long-ascent-complex.jpg) |
| **Tower** — swing arms, crew access and floodlights | **Complex** — hardstand, tanks, water tower, hall and coast |
| ![Coast](docs/long-ascent-coast.jpg) | **Coast** — tidal flats, offshore islands and open water beyond Pad 01 |

These environment captures are made with the HUD hidden; the Coast view shows the shoreline, the tidal shallows and the far islands that sit behind the pad in the other framings.

Every detail is real geometry or a procedural shader:

- **Long Ascent 07** — orange insulated core stage with black/white roll-pattern bands, white side boosters with navy bands, a white service module, a conical crew capsule with windows, a slender launch-abort truss tower, five core engines and four booster engines, folded grid fins, raceways, weld seams, umbilical lugs and crisp runtime-generated markings (`LONG ASCENT`, `07`, `MERIDIAN` booster wordmarks).
- **Pad 01** — octagonal flame-hardstand with painted hazard bands, walk-in flame opening, access stairs, railings, launch table, hold-down arms, rainbird deluge risers and pipework.
- **Service tower** — 114 m grey steel lattice tower, platforms and stairs, an elevator shaft, floodlight banks, a hammerhead crane, four swing arms and a docked crew-access room, with red beacons on top.
- **Support site** — integration hall with barrel-vault roof and illuminated operations sign, mission-control annex with dishes, two propellant spheres (LOX / CH4), a water tower, three lightning masts with catenary conductors, floodlight masts, a tanker, pickups, cable reels, containers and a services road.
- **Landscape** — a 12 km coastal heightfield with rolling grass fields, dune ridges, rocky headlands and rocky offshore islands; thousands of alpha-tested grass and shrub cards; an engineered flat for the launch site; and a shoreline height field that drives shallow-water colour and foam on the 160 km sea. A buoy and service vehicle headlights add scale.
- **Living atmosphere** — blue morning sky with a real volumetric cloud deck you can climb through, a high side-lit sun, long soft shadows, lens bloom, and soft camera-facing deluge steam / cold-vapour particles that sit correctly against geometry.

<p align="center"><img src="docs/long-ascent-mobile.jpg" width="300" alt="Long Ascent on a phone-sized viewport"></p>

## The Pookoo engine

Pookoo is deliberately small, readable and dependency-free. The engine, the game, the in-engine HUD and the input shell are C++20, compiled to WebAssembly with Emscripten and the emdawnwebgpu port; the WebGPU C API and WGSL are the only runtime underneath them. The WGSL sources live alongside the C++ and are resolved at build time by a small include preprocessor. The Long Ascent page contains only a WebGPU canvas, font declarations, credited Earth-map preloads and the generated Emscripten loader — the visible HUD is painted by the C++ game and composited by the WebGPU renderer, not by HTML.

| Layer | What it does |
| --- | --- |
| **Core** (`pookoo/include/pookoo/engine.hpp`, `pookoo/src/runtime/engine.cpp`) | Adapter/device and surface setup, quality tiers, DPR and pixel budgets, render-target sizing, the animation loop, pause/time-scale, telemetry, device-loss callback. |
| **Renderer** (`pookoo/src/render/renderer*.cpp`, `renderer.hpp`) | WGSL module compilation, pipeline and bind-group layouts, mesh/texture upload, environment bake, shadow-map fitting, the full frame graph and quality-dependent shadow-map sizing. |
| **Scene** (`pookoo/src/scene/scene.cpp`) | `Scene`, `Node` hierarchy with Euler or quaternion orientation, `Mesh`, `PerspectiveCamera`, `Sky` configuration, point lights, fog, post settings, particle systems and an `OrbitRig` helper. |
| **Geometry** (`pookoo/src/core/geometry.cpp`) | Box, quad, plane, lathe/revolved surfaces, cylinders/cones, spheres, curved decals, swept tubes, catenaries, beams and a merging `MeshBuilder` that turns thousands of parts into a handful of draws. |
| **Materials & assets** (`pookoo/src/material/material.cpp`, `pookoo/src/platform/canvas2d.cpp`) | PBR/foliage/terrain/pad/water/flame/plume/planet/atmosphere material definitions, sRGB linearisation, C++-driven Canvas2D procedural textures (signage, wordmarks, grass/shrub cards, tileable turf and particle noise), text decals and LED signs. |
| **Math & noise** (`pookoo/include/pookoo/math.hpp`) | Column-major `mat4`, quaternion helpers, projectors, inverse/transpose/normal matrices, colour conversion, seeded RNG, value noise and fBm. |
| **Shaders** (`pookoo/shaders/*.wgsl`) | Sky model with a star field and altitude-aware horizon, IBL baking, shadow depth, PBR/foliage/terrain/pad/water/flame/plume/planet/atmosphere materials, a world-space volumetric cloud pass, soft particles, bloom and composite. Includes are resolved into `src/shader_sources.hpp` at build time. |
| **Game** (`game/src/scenes/meridian/`, `game/src/scenes/orbit/`, `game/src/objects/`, `game/src/flight/`, `game/src/ui/`) | The Meridian complex (about 193 draws and 550K triangles at rest, built procedurally at load), the Rocket Pod in Orbit scene and its full-orbit map, the manual flight model and navball, scene switching, the camera/input shell and the **engine-drawn HUD**. Scene entities derive from `game::Object` and are owned by `game::GameScene`; the rocket is split into dynamic core, upper and booster hierarchies with separate flame meshes, and a hidden 600 km scaled-space planet is generated for high-altitude flight. |

### Frame graph

1. **Shadow pass** — a fitted orthographic sun map (`depth32float`, 4K by default) with normal-offset PCF and per-pixel Vogel-disk rotation.
2. **Opaque HDR pass** — the procedural sky is drawn full-screen, then PBR/foliage/terrain/pad/water geometry, all into a 4× MSAA `rgba16float` target.
3. **Linear-depth MRT** — the same pass also writes per-pixel view distance (with a sky sentinel) through a resolved `r16float` target. This is what lets particles fade where they intersect real geometry without a depth pre-pass.
4. **Volumetric cloud pass** — the opaque colour is resolved, then a full-screen ray march integrates a world-space cloud field against the resolved scene distance and writes the cloud-composited colour back into the MSAA target. A 64³ tileable noise volume (fBm body, two Worley billow channels and a fine fBm channel) is generated once at startup; marching uses adaptive steps, a camera-distance LOD for the finer octaves and a short sun-direction light march with a dual-lobe multiple-scattering approximation.
5. **Transparent pass** — textured decals, additive rocket exhaust and soft steam/vapour and exhaust billboards share the MSAA target and depth buffer, then resolve to HDR for post. Because clouds are composited before this pass, particles always sit in front of the deck.
6. **Bloom** — a Karis-weighted bright pass, then six downsample levels with normalized 13-tap weights, mixed back in the composite. The visible sun disc is masked out of the bright pass so the sun stays a crisp round disc instead of blooming into a halo.
7. **Composite** — exposure, bloom, ACES filmic tone mapping, saturation/contrast grade, warm-highlight/cool-shadow split tone, vignette, display-space film grain and sRGB encoding.
8. **Engine HUD overlay** — the game paints its HUD into an RGBA bitmap; `Renderer::setUiImage` uploads it and a fullscreen, straight-alpha WebGPU overlay pass composites it over the finished frame. The page never adds DOM controls on top of the canvas.

The opaque and transparent submits are split on purpose: the resolved depth MRT is only read in the second submit, so no texture is ever sampled while it is a render target.

### Lighting and material model

- **Direct sun** — GGX specular, correlated Smith visibility, Burley diffuse, Schlick Fresnel and optional clearcoat, tinted by the sky’s sun colour and intensity.
- **Point lights** — up to four local lights with inverse-square falloff, windowing and a warm tint; the Meridian scene uses four to stand in for floodlights and bounce.
- **Image-based lighting** — at scene load Pookoo renders the procedural sky into a 256² source cube, prefilters it into a six-level roughness cube (20-tap GGX) and convolves a separate 32² irradiance cube with a cosine-weighted hemisphere. The sun disc is left out of the bake: direct sunlight already provides it analytically, and keeping it out avoids baked hot spots on rough materials. Rocks, concrete and foliage read correctly as a result.
- **Shadowing** — the sun map is fitted from the scene’s shadow-caster bounds with a user override; the binding offset and PCF radius are tunable. Terrain and water are receiver-only.
- **Atmosphere** — the sky shader blends an art-directed morning gradient with analytic sun glow, a limb-darkened HDR sun disc, a cool dust band opposite the sun and a procedural star field for high-altitude flight. The same `skyRadiance()` (with the painted cloud approximation) powers the IBL bake, so reflections, ambient light and the visible horizon agree, while the direct view uses `skyRadianceClear()` and the renderer's volumetric cloud pass.
- **Volumetric clouds** — a world-space cloud field centred on `Sky::cloudAltitude` with nominal depth `Sky::cloudThickness`, ray-marched at 64 adaptive steps with per-pixel jitter. A low-frequency weather map sets each bank's local condensation level and vertical development, so cloud bases and tops rise and fall across the field instead of resting on one horizontal plane. Coverage comes from the slow weather map, the body from a warped 3D fBm plus rounded Worley billows, and the edges from two finer Worley/fBm erosion octaves (dropped with distance by a simple LOD). Light marching toward the sun is combined with a cool ambient fill, forward-scattering sun tint and powder darkening. Because the field and its wind drift live in world space, moving the camera produces full parallax, the rocket is correctly occluded when it enters a bank, and the deck is passed through rather than fading over the rocket.
- **Ocean anti-aliasing** — the Nerid sea filters its analytic swell and texture ripples against the pixel footprint, widens the environment-reflection LOD and sun-glint lobe with distance, and samples foam and shore-height depth through mip chains. During flight the near plane tightens as the vehicle climbs, preserving depth precision for distant shorelines while the rocket stays in view. This removes the pixel-scale sparkle and crawling that would otherwise appear when the tracking camera moves quickly over the coast.
- **Scaled-space planet** — above the local frame's useful range a 600 km globe takes over. With the satellite maps loaded it is the same real Earth, material recipe and tilt/spin rig as Rocket Pod in Orbit. If the maps fail, the shared procedural fallback paints the albedo and coverage maps once at load and high-frequency tiling noise adds cloud breakup and surface grain in the shader. A limb-relative air glow provides the blue edge without washing the surface, and the flight hands off through a height-fog veil rather than a hard pop. The camera far plane expands for the planet and contracts again on return to the pad. KSP uses the same broad idea: detailed local terrain near the camera, a low-detail planet proxy in scaled space, and a separate atmosphere layer.
- **Materials** — `pbr` (optional base-colour, normal, ORM and emissive maps, clearcoat, LOD bias for crisp distance markings), `foliage` (early-discard alpha-cutout cards for grass and shrubs, with a near-camera cull to protect fill rate during camera moves), `flame` (unlit additive exhaust with procedural flicker), `planet` (either the procedural scaled-space surface and clouds or real day/cloud/night satellite maps), `atmosphere` (additive limb glow), plus dedicated `terrain`, `pad` and `water` shaders. PBR materials receive world-space micro-normal/roughness breakup, height fog, contact shadowing and AO from the ORM texture.
- **Standard texture pack** — materials bind default 1×1 textures when maps are missing, so procedural materials and textured materials share one pipeline and one bind-group layout.
- **Terrain** — layered field/season masks, a tileable Canvas-baked turf albedo sampled at two scales, 1–3 m clump variation, slope/elevation rock blending, wind-rippled sand and dark wet shoreline; vegetation is real alpha-cutout cards (three crossed planes per clump) scattered by noise and excluded from paved and structural areas.
- **Water** — a per-scene shoreline height texture drives depth-based shallow/deep colour and shore foam; wave normals combine analytic swell trains with mip-filtered texture ripples; Fresnel reflection samples the prefiltered sky; sun glitter uses a controlled two-lobe sparkle. Distant slopes are flattened using view distance to suppress specular aliasing.
- **Particles** — one instanced draw per effect. The vertex shader animates positions, growth, turbulence and billboard orientation from per-instance data; the fragment shader samples a tileable noise texture for density and self-shadowing, then uses the resolved scene depth for soft intersection fades. An angular size clamp prevents a close puff from blanketing the frame. A system marked `dynamic: true` has its instance buffer rewritten every frame; the launch uses this for the pad cloud and exhaust trail that follow the moving vehicle.

### Quality tiers

| Preset | Scene scale | Scene render cap | Scene DPR cap | Shadow map |
| --- | ---: | ---: | ---: | ---: |
| **Cinematic** | 1.12× | 3.3 MP | 1.6 | 4096² |
| **High** (default) | 1.0× | 2.4 MP | 2.0 | 4096² |
| **Balanced** | 0.86× | 1.3 MP | 1.5 | 2048² |
| **Performance** | 0.72× | 0.5 MP | 1.25 | 1024² |

The canvas, swap chain, composite and engine HUD now follow the display's real
pixel density (capped at 16 MP / 8192 px for extreme displays). Quality presets
only reduce the internal **3D scene** target, bloom work and shadow size; the
completed 3D image is upscaled into the full-resolution frame and then covered
by the native-resolution HUD. That keeps text crisp on 2×/3× displays without
paying for a full-resolution 3D scene. Switching quality recreates only targets,
bloom bind groups and the shadow map; pipelines are compiled once at boot.
Graphics quality and camera-drift preference are remembered in `localStorage` and
can be overridden by the URL.

### Use Pookoo from C++

The engine is a normal C++20 static library. Add `pookoo/include` to the include path, link `pookoo/build/libpookoo.a`, and finalise the WASM module with the game sources, exactly as `game/build.sh` does.

```cpp
#include "pookoo/engine.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"

using namespace pookoo;

EngineCallbacks callbacks;
callbacks.onBeforeRender = [](float dt, Engine& engine) { /* camera pose for this frame */ };
callbacks.onFrame = [](float dt, Engine& engine) { /* post-frame HUD / telemetry work */ };
Engine* engine = new Engine("#stage", "high", callbacks);
engine->init([engine]() {
    Scene* scene = new Scene("my-scene");
    scene->sky.azimuth = 1.35f;
    scene->sky.elevation = 18.0f;
    scene->camera.setPose({16, 6, 22}, {0, 4, 0}, 45.0f);

    MeshBuilder builder("crate");
    builder.add(boxGeometry(2, 2, 2));
    Material* mat = pookoo::material("crate").color("#c9c6bd").roughness(0.45f)
        .metallic(0.2f).clearcoat(0.35f).build();
    scene->add(new Mesh(new Geometry(builder.build()), mat, "crate"));

    engine->setScene(scene);   // uploads resources and bakes the sky IBL
    engine->start();           // runs the frame loop
}, [](const std::string& error) { /* show an error */ });
```

Useful entry points (all declared in `pookoo/include/pookoo/`):

- `Engine` — `init(onReady, onError)`, `setScene(scene)`, `start()`, `stop()`, `setPaused(bool)`, `setRenderingEnabled(bool)`, `setQuality(name)`, `setTimeScale(n)`, `applySize()`; configure it with `EngineCallbacks{onStage, onDeviceLost, onBeforeRender, onFrame}`.
- `Renderer` — `setUiImage(rgba, width, height)` / `setUiVisible(bool)` upload an engine-painted HUD bitmap for the final overlay pass; `setShadowMapSize`, frame stats, resize and output sizes are also public.
- `Scene` — root `Node` hierarchy, `PerspectiveCamera`, `Sky`, point lights, fog, `post` settings and `onUpdate(dt, time)`. Mark moving meshes `dynamic = true` so their object uniforms are rewritten each frame.
- Geometry — the `MeshBuilder` primitives (box, quad, plane, lathe, cylinder, sphere, curved decal, tube, catenary, beams) and `Geometry` buffers with bounds.
- Materials — `MaterialBuilder` via `pookoo::material(name)…build()` with the `pbr`, `foliage`, `terrain`, `pad`, `water`, `flame`, `planet` and `atmosphere` shaders; procedural textures via `canvasTexture`, `Canvas2D`, `textDecal`, `lightSignTexture`, `flagTexture`, `particleNoiseTexture` and `TextureAsset`.
- `FxSystem` and `scene->fx` for soft-particle systems (see `buildSteam()` and the dynamic `flight-smoke` bank in `game/src/scenes/meridian/effects/effects.cpp`).
- `scene->terrainMap`, `terrainMapTransform`, `terrainMapRange` for terrain/water shaders that need a CPU-baked height field.

The game is the worked example: `game/src/scenes/meridian/meridian_scene.cpp` assembles the ground scene from terrain, launch-complex, support and vegetation objects; `game/src/scenes/orbit/orbit_scene.cpp` builds the satellite-map planet, spinning hierarchy, tight shadow fit, procedural rocket pod and full-orbit map; `game/src/objects/` contains one folder per object type; `game/src/flight/` holds the flight model and navball; and `game/src/ui/` is the application shell, in-engine HUD integration, input and hook. See [`game/README.md`](game/README.md) for the object model and scene ownership.

## Project layout

```text
pookoo/
  README.md                  engine notes, module map and renderer design
  include/pookoo/            public engine headers (math, geometry, scene, material,
                             canvas2d, renderer, engine)
  src/core/                  geometry.cpp
  src/scene/                 scene.cpp
  src/material/              material.cpp
  src/platform/              canvas2d.cpp
  src/render/                renderer facade, pipelines, resources, targets,
                             environment, clouds, frame submission and internals
  src/runtime/               engine.cpp
  src/shader_sources.hpp     generated shader embedding
  shaders/                   WGSL sources
  scripts/embed_shaders.py   resolves //#include and writes src/shader_sources.hpp
  tests/geometry_audit.cpp   primitive winding/normal regression audit
  build.sh                   builds pookoo/build/libpookoo.a
game/
  README.md                  game notes, object model, orbit map and build/test steps
  include/game/
    core/                    Object, GameScene, CameraPreset, world constants
    common/                  shared PartMap helper
    objects/                 one folder per object type (rocket, terrain, launch pad,
                             service tower, hangar, tank farm, water tower,
                             lightning protection, floodlight mast, ground support,
                             vegetation, Nerid planet, rocket pod, orbit map)
    scenes/meridian/         MeridianScene + materials/textures/effects
    scenes/orbit/            OrbitScene, OrbitPodController, orbit display state
    flight/                  RocketFlight, flight data and navball
    ui/                      HUD API, application shell and debug hook
  src/                       C++ implementations mirroring the include tree
  build.sh                   compiles the game and links pookoo/build/libpookoo.a
web/
  index.html                 bare WebGPU canvas, font declarations, Earth preload and module loader
  assets/fonts/              vendored Barlow, IBM Plex Mono and AkiNixie fonts + licences
  assets/earth/              credited Earth day, cloud and night maps + CREDITS.md
  wasm/long-ascent.js        generated Emscripten loader (toolchain glue)
  wasm/long-ascent.wasm      the C++ engine + game + engine-painted HUD
  aether/                    archived Aether Drift web build (legacy prototype)
tools/
  cdp_pookoo.mjs             generic headless-Chrome screenshot/probe harness
  hud_e2e.mjs                in-engine HUD action, hover/key and hit-region checks over CDP
  long_ascent_e2e.mjs        camera, pause, hide/restore, quality and input checks for Meridian
  orbit_e2e.mjs              orbit cameras, full-orbit map, control and deep-link checks
  launch_e2e.mjs             launch control, KSP keys, staging and mission checks over CDP
  stage_map_e2e.mjs          orbit-map access at the pad, before ignition and every launch stage
  geometry_audit.mjs         compiles and runs the C++ winding/normal audit
  ui_capture.mjs             headless-Chrome capture helper for the game HUD
docs/
  hud.md                     in-engine HUD architecture, device rules, API and research notes
  ui/                        engine-HUD review captures (flight, trajectory, result, orbit, mobile)
  long-ascent-*.jpg          Long Ascent captures (hero, launch, tower, complex, coast, mobile,
                             flight, altitude, result)
  rocket-pod-*.jpg           Rocket Pod in Orbit captures (interface, hero, control, Earth, night)
  long-ascent-design.md      earlier design study kept for reference
  aether/                    archived Aether Drift captures
```

### Renderer notes

- WGSL files can include each other with `//#include "file.wgsl"`. `pookoo/scripts/embed_shaders.py` resolves and deduplicates the includes at build time and emits `src/shader_sources.hpp`; the renderer compiles those embedded sources at boot and surfaces compile errors with file/line information in the page and console.
- The cube faces are baked in `+X, -X, +Y, -Y, +Z, -Z` order with a shared direction function in `env_source.wgsl` and `env_filter.wgsl`. The sky background and both bake paths call the same `skyRadiance` function.
- All static scene parts are merged by material through `MeshBuilder`; the few alpha-cutout foliage cards are merged per material as well, and the stageable rocket keeps its core, upper stage and twin boosters as separate dynamic hierarchies. That is why a scene with hundreds of railing posts, tower beams, pipes, bolts, grass clumps and shrubs costs only about 193 draw calls at rest, with a handful more while flying.
- The frame UBO is 736 bytes and the object UBO is 192 bytes, both laid out by hand to match the WGSL structs; texture bindings are uniform across material kinds. The GPU-side code makes no per-frame allocations in the steady state.
- `tools/geometry_audit.mjs` verifies that triangle winding and vertex normals agree for every built-in primitive — the invariant that was violated by an early lathe/cylinder bug and made the rocket look transparent — and that the sphere generator now faces outward. The latter guards the planet, which had been rendering its far hemisphere inside-out; that is what let a day-lit Earth appear while the sun sat off-screen.

## Testing

The browser test harnesses need Node 22+ (for the built-in WebSocket) and Google Chrome; set `CHROME` if it lives somewhere else. The geometry audit needs a host C++20 compiler (`c++`, or set `CXX`). Rebuild the WASM module, start a server, then run the checks:

```bash
./game/build.sh
./serve.sh 8081 &
node tools/geometry_audit.mjs
node tools/hud_e2e.mjs http://127.0.0.1:8081/
# 39/39 checks: engine-painted buttons clicked at their recorded centres — scene switch,
# camera keys, drift, quality, pause, hide/restore, launch, stage, abort, orbit pilot,
# orbit map, engine burn, orbit exit, result dialog, continue, keyboard hide, HiDPI
# texture resolution and zero console errors.
node tools/long_ascent_e2e.mjs http://127.0.0.1:8081/
# 27/27 checks: presets + transitions, pointer drag orbit, wheel zoom, hold/resume clock,
# HUD hide/restore, keyboard shortcuts, quality cycle, settled frame rate and no errors.
node tools/orbit_e2e.mjs http://127.0.0.1:8081/
# 66/66 checks: scene switch, orbit camera keys and 1–6, pointer orbit, wheel zoom,
# double-click recentre, full-orbit map key and pilot map toggle, Pilot RP-01 entry,
# control HUD state, SAS prograde alignment, main-engine burn and cutoff, RCS, SAS modes,
# manual attitude, time warp, orbit reset, exit framing, return to Meridian, direct deep link,
# and the shared real Earth material on both scenes.
node tools/launch_e2e.mjs http://127.0.0.1:8081/
# 61/61 checks: launch control, Space ignition, KSP attitude/throttle/SAS/RCS keys,
# booster + core staging, reset, full 360° flight-camera orbit, launch time warp
# (engine-cut gating, ×5/×20 stepping, accelerated mission time, throttle drop), a
# fast-forwarded 100 km ascent with result/continue, the real-Earth scaled-space hand-off,
# crash result and no errors.
node tools/stage_map_e2e.mjs http://127.0.0.1:8081/
# 22/22 checks: the HUD map key and M shortcut on the pad, before ignition, while
# staging and after reset; the launch simulation keeps running during the map view;
# the map restores camera, environment and a clean scene switch.
```

For arbitrary screenshots, deep-link inspection or quick experiments:

```bash
node tools/cdp_pookoo.mjs --url http://127.0.0.1:8081/ --out test/hero.png --wait 3000
node tools/cdp_pookoo.mjs --url 'http://127.0.0.1:8081/?preset=tower&hud=0&auto=0&paused=1' \
  --width 1920 --height 1200 --out test/tower.png --wait 2500
```

The test run reported in this README was performed in headless Chrome 159 on an Apple M3 Pro (Metal) at 1× device pixel ratio. High quality held a locked 60 fps at 1440×900 and 1920×1200 with the default MSAA/HDR/shadow settings, including during powered flight with the navball, exhaust flames and dynamic smoke active, and in the 14 km scaled-space planet view. The E2E suite intentionally leaves `--shots` off while measuring sustained frame rate; headless Chrome's screenshot capture can starve the frame loop in the middle of a run, while the standalone captures in `docs/` were taken with the same High preset at a steady 60 fps.

## Status and limitations

- **WebGPU is required.** There is no WebGL fallback and no HTML error panel; if WebGPU is missing or the device is lost, the game logs the failure to the console and raises a native browser alert. Test on a current Chrome/Edge first; Safari and Firefox WebGPU support varies by release and driver.
- **Single sun shadow map**, fitted to the active scene’s casters (the launch complex at Meridian, or the pod with a tight pod-sized fit in orbit). There are no cascaded shadow maps, SSAO, screen-space reflections or temporal anti-aliasing. The HUD label “Shadow 4K” describes the sun map.
- **Forward renderer.** Up to four point lights and one directional light; no clustered light culling or many-light deferred path.
- **Geometry is procedural and ships with the code.** There is no glTF/OBJ/FBX importer, skeletal animation, general rigid-body physics, audio engine, save system or networking layer. Both scene builders generate their own meshes, animation, camera rig, shader materials and (at Meridian) particle instances in C++ at load. The HUD is painted by the C++ game into a Canvas2D bitmap and composited by the WebGPU overlay pass; it is not a DOM layer.
- **Launching is a point-mass ascent to 100 km, not orbital flight.** The current flight controller models stage masses, thrust, specific impulse, propellant, gravity and drag; gravity falls off with the 600 km planet radius, but the trajectory is integrated against a local vertical rather than an orbit. There is no orbital mechanics, RCS translation, landing or recovery in the launch flight controller yet. Its time warp only compresses the existing fixed-step ascent while the main engine is cut; it does not add on-rails orbital propagation. The map's ellipse is an instantaneous two-body projection of the current launch state for orientation, not a propagated orbit or a change to the flight model. The high-altitude globe uses the same real satellite Earth imagery as orbit, but its 600 km radius and the hand-off from the fictional local Meridian terrain are game-scale simplifications, not a terrain-accurate reconstruction; the space HUD's apogee and time-to-apogee are vertical ballistic estimates, not orbital elements. The camera can orbit a full 360° and swing above or below the vehicle, with a ground guard near the pad. The manual launch has three stage commands and a target of the 100 km space line; the wider campaign, docking, contracts and multiplayer in the design study remain unimplemented. The separate Rocket Pod in Orbit scene is a flyable low-orbit demonstration with the simplified orbit controller described above.
- **External assets.** The only non-code assets are the three credited Earth maps in `web/assets/earth/` (NASA Blue Marble, NASA Black Marble and Solar System Scope clouds) and the vendored instrument fonts in `web/assets/fonts/` (Barlow, Barlow Condensed, IBM Plex Mono and AkiNixie). Every mesh, sign, marking, sky, procedural texture and noise field is generated in code; scene text decals are rasterized through Canvas2D at load.
- **Foliage is card-based.** Grass and shrubs are alpha-cutout cards (three crossed planes per clump) rather than full blade-level geometry, trading a little silhouette fidelity for draw-call and triangle economy. A near-camera fragment cull keeps camera fly-throughs from filling the screen with a single card.
- **Performance figures are one machine.** Headless Chrome is a moving target for timing; use the live FPS readout in the engine metadata strip as the source of truth and drop to Balanced or Performance on integrated GPUs.

## Legacy prototype: Aether Drift

The earlier C++ → WebAssembly fly-through prototype remains in the repository untouched under `web/aether/` (open `/aether/` once the server is running) and its source lives in `src/`, `shaders/`, `build.sh`, `tools/embed_shaders.py`, `tools/cdp_shots.mjs` and `tools/cdp_controls.mjs`. Its captures moved to `docs/aether/`. It shares the WebGPU/WGSL and Emscripten toolchain background with Pookoo, but Pookoo’s runtime is independent and does not use those files.

The previous JavaScript implementation of Pookoo and the Long Ascent shell, Meridian scene and flight controller is preserved for reference in `docs/legacy-js-archive.zip`. It is not loaded, built or required by the game: the page now runs only the C++ module in `web/wasm/`, and the source of truth for the engine is `pookoo/` and for the game is `game/`.

## Earth imagery credits

The Rocket Pod in Orbit scene loads three external equirectangular maps from [web/assets/earth/](web/assets/earth/); nothing else is fetched at runtime and no other external image assets are used.

- **Day map** — NASA Blue Marble, `BlueMarble_ShadedRelief_Bathymetry` (land surface, ocean colour, sea ice, shaded relief and bathymetry), served at 4096×2048 by NASA GIBS/ESDIS. NASA Earth Observatory / NASA GIBS.
- **Night map** — NASA Black Marble, `VIIRS_Black_Marble` (2016 composite), served at 4096×2048 by NASA GIBS/ESDIS. NASA Earth Observatory / NASA GIBS.
- **Cloud map** — [Solar System Scope](https://www.solarsystemscope.com/textures/) `2k_earth_clouds.jpg`, licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), based on NASA Earth observation data.

The exact source URLs and licence notes are recorded in [web/assets/earth/CREDITS.md](web/assets/earth/CREDITS.md). The maps are resized to the canvas dimensions used by the renderer (4096×2048 day and night, 2048×1024 clouds; halved on phones) and credited in the orbit scene card.

## Credits

- The Pookoo engine, the Long Ascent: Meridian Launch Complex and Rocket Pod in Orbit scenes, interface and captures in this repository are original work.
- Earth satellite imagery and clouds are credited separately under [Earth imagery credits](#earth-imagery-credits).
- WebGPU and WGSL via the browser’s native implementation.
- The C++/WebAssembly build uses Emscripten and the emdawnwebgpu port.
- The Meridian complex is fictional; any resemblance to real launch pads is affection, not affiliation.
