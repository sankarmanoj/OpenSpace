# Long Ascent in-engine HUD

The Long Ascent interface is drawn by the game engine, not by the page.
`web/index.html` contains a WebGPU canvas, font declarations, Earth-map
preloads and the Emscripten module loader — no HUD markup, no HTML buttons, no
CSS skin and no UI JavaScript. Every visible control, readout, dialog and HUD
layer is painted in C++ and composited inside the WebGPU frame.

The HUD is deliberately a piece of **cockpit instrumentation** rather than a
web dashboard, following the front-panel logic of the Braun T1000 reference.
The skin is intentionally minimal: plates are small translucent dark backplates
with hairline edges, the control faces stay solid for affordance, and as much
of the scene as possible is left uncovered.

![In-engine flight HUD](ui/flight.png)

*Flight HUD — mission clock, staging stack, Nixie flight data, event
annunciator, rotary throttle, navball, analog G meter and stage key, all
rendered by the engine.*

![HiDPI HUD detail](ui/hidpi-crop.png)

*HiDPI close-up at device pixel ratio 2 — the glyph edges are rendered at the
canvas's native resolution rather than upscaled from a smaller HUD bitmap.*

## Device language

1. **The scene is the frame; the HUD is a light transparent layer.** Plates are
   small translucent dark backplates with hairline edges rather than solid
   metal casings. Keys, knobs and the stage control keep solid ivory faces;
   selected controls and primary actions are orange. Blue is reserved for the
   orbital scene and red for abort / flight failure.
2. **One readout window, many channels.** Desktop flight data is a single
   compact readout bank with six fixed-width Nixie channels. Values pad with
   leading zeroes so the digits do not jump as they change. Non-numeric states
   (`ESCAPE`, `—`) fall back to a lit word window instead of pretending to be
   tubes.
3. **The controls are the instrument.** The throttle is a fluted ivory knob
   with an orange index; the G gauge is a small moving-coil meter with a cream
   face; the navball is a real bezel-mounted ball; the stage control is a
   large orange throw-key. The quality selector is a rotating ivory knob.
4. **Detail stays inside the controls.** Bevels, tube shadows, the navball
   bezel, printed scales and a tuning-eye signal lamp are kept to the few
   controls that earn them. Panels themselves carry no screws, metal casing or
   stretched texture.
5. **Game first.** The page never overlays HTML cards or toolbars. HUD
   interaction uses hit regions recorded while the engine paints; the same
   regions drive mouse and touch input. The layout is responsive: the desktop
   cockpit compresses into a thumb-reachable deck on phone-sized screens.
6. **Read the instrument, not the chrome.** Instrument labels are sized to be
   read at arm's length, and a readout cell spends its width on the label and
   value rather than on gutters: the label sits to the left of its value on the
   same optical centre line, so there is no dead band below the text or beside
   the digits. The stage column is filled by its IGNITE/STAGE throw-key, with
   the SPACE cap and the SAS/RCS/mode chips packed underneath it instead of
   floating across the throttle and G banks.

## What is on screen

- **Top chrome** — compact translucent rack with scene keys (`SCENE`), a green
  tuning-eye signal display, camera drift toggle, graphics knob, pause,
  fullscreen and hide keys. In flight/orbit control the rack reduces to the
  status lens plus pause, fullscreen and hide.
- **Explore plate** — compact translucent mission card with a
  **range/orbit clock** Nixie window, tuner scale,
  status annunciator, headline, briefing and the orange launch / blue orbit
  pilot key. The range clock follows scene time.
- **Flight data bank** — six Nixie channels (altitude, vertical speed,
  downrange, TWR, mass, max Q) in tight label/value cells, an objective bar and
  a compact key legend.
  Its header carries a WARP ×1–×100 badge, and the mission-clock phase chip
  reports WARP ×N while launch time is compressed; both read the same flight
  time-warp state as the keyboard controls.
  Above 70 km the right-hand bank becomes the **trajectory** instrument: a
  ballistic profile chart with the planet limb, atmosphere, 100 km line,
  current position and estimated apogee, plus altitude, vertical speed,
  apoapsis estimate and time-to-apoapsis. An **Orbit map** key sits above the
  navball (also **M**) and stays available before ignition, in every stage and
  through the coast; the map is a camera view, so the flight sim keeps running.
- **Staging rack** — three fixed stage rows with ideal delta-v, propellant
  bars, spend/active states and the vehicle total.
- **Lower console** — split across the bottom corners so the bottom centre
  stays clear. The bottom-left panel carries the rotary throttle with printed
  270° scale and ivory knob, analog G meter, stage/engine control with a large
  throw-key, and SAS/RCS/mode chips tucked under that key. The bottom-right
  panel carries the bezel-mounted navball with the speed display above and
  heading/pitch below.
  Orbit control uses the same panels with a blue thrust instrument and engine
  key.
- **Events and result** — an in-engine annunciator banner for launch events
  and a full-screen modal result card with flight statistics and action keys.
- **Compact layout** — a two-panel lower deck with a smaller knob and engine
  key on the left and the smaller navball on the right, plus floating
  map/exit or abort keys. The top rack and mission clock stay, while secondary
  banks are hidden to keep the scene visible.

## Architecture

| File | Role |
| --- | --- |
| `game/include/game/ui/hud.hpp` | `HudFrame` state input, `HudAction`, hit result and public `Hud` API |
| `game/src/ui/hud.cpp` | The entire painted interface: panels, Nixie tubes, meters, knobs, dialogs, layout, hit regions and responsive branches |
| `game/src/ui/app.cpp` | Game state, input routing, `App::refreshHud` frame fill and `App::dispatchHud` actions |
| `pookoo/shaders/overlay.wgsl` | Fullscreen UI overlay shader (RGBA display-referred texture, straight-alpha blend) |
| `pookoo/include/pookoo/renderer.hpp` | `Renderer::setUiImage` / `setUiVisible` |
| `pookoo/src/render/renderer*.cpp` | Overlay pipeline, UI texture, bind group and final pass |
| `pookoo/include/pookoo/canvas2d.hpp` | C++ Canvas2D API used to paint the HUD bitmap |
| `web/index.html` | Bare game canvas, font declarations, Earth-map preload and module loader |

The frame path is:

1. `App::refreshHud()` assembles a `HudFrame` from live engine state: scene id,
   preset, pause/mode flags, flight/orbit telemetry, event and result state,
   resolution, FPS and triangle count.
2. `Hud::update` redraws its Canvas2D bitmap when its cadence elapses or an
   input/state change invalidates it. `Hud::Impl::draw` registers its button
   rectangles while painting.
3. `App` calls `Renderer::setUiImage` with the RGBA pixels. The renderer
   uploads a `RGBA8Unorm` texture and samples it in the final WebGPU overlay
   pass after the cinematic composite.
4. Mouse, wheel, keyboard and touch handlers test the recorded hit regions.
   Buttons dispatch through `App::dispatchHud` into the existing C++ game
   actions (`startFlightMode`, `setPreset`, `stage`, etc.). Pointer actions no
   longer bind to DOM elements.

No C++ HUD identifiers were renamed for the engine port. The state previously
written to DOM elements is now the data the HUD paints. The `window.__pookoo`
debug hook exposes `hudButtons()` (painted button rectangles and action names),
`getUiState()` and the existing camera/flight/orbit state for automated tests.

## Composition and performance

- HUD textures are rendered at the canvas's native device-pixel resolution, so
  text is not upscaled on Retina/HiDPI displays. The layout itself is authored
  in CSS pixels and scaled through the Canvas2D transform. Safety caps of 8192
  pixels per dimension and 16M RGBA pixels bound the texture on extreme display
  configurations.
- Redraw cadence is mode-dependent: 30 Hz in flight/orbit control, 2 Hz in
  explore, 20 Hz for results/events and 2 Hz when the interface is hidden.
  Pointer hover and state changes invalidate the current bitmap immediately.
  Explore is mostly a static instrument plate; only its range clock advances.
- The overlay texture is read back with `willReadFrequently` on the offscreen
  2D canvas and is updated only when the HUD actually redraws.
- Result dialogs clear the background hit list and add a full-screen blocker;
  the hidden HUD paints only its restore key.

## Adding a control

1. Add a value to `HudAction` in `game/include/game/ui/hud.hpp`.
2. Paint the control and call `addButton(rect, HudAction::YourAction, param)`
   while drawing. Use `isHover` / `isPressed` for the tactile state.
3. Handle the action in `App::dispatchHud`.
4. If it needs a diagnostic handle, extend `getUiState()` or use the painted
   `hudButtons()` list in `tools/hud_e2e.mjs` to click it with real input.

## Research and references

- **Braun T1000 world receiver (Dieter Rams, 1963)** — principal reference for
  the Classic front-panel logic: brushed metal case, one acrylic-covered
  tuning scale, ordered white controls and one orange action key. See the
  [Powerhouse Collection record](https://collection.powerhouse.com.au/object/474059),
  the [V&A record](https://collections.vam.ac.uk/item/O168288) and
  [Braun's T1000 history](https://www.braun-audio.com/en-CH/worldfirsts).
- **Dieter Rams on colour** — colour as a functional signal:
  [rams-foundation.org — Colours](https://rams-foundation.org/magazine/texts/colors/).
- **NASA Apollo lighting and controls** — annunciator pushbuttons, integrally
  lit legends and caution lamps informed the lamp hierarchy:
  [Apollo lighting system](https://www.nasa.gov/wp-content/uploads/static/history/alsj/tnD7290Lighting.pdf).
- **Nixie tubes** — glass envelopes, stacked cathodes and neon glow. The digits
  use the [AkiNixie Number Font by Chiaki Inari Shrine](https://chiaki.ch/en/fonts/nixie)
  (CC BY-SA 4.0), including its cathode ghost. Frank Buchwald's
  [Nixie Machine](https://www.madgallery.net/files/press/nixie-machine/_texts/Nixie-Machine_RU.docx)
  and the [ZIN18 Nixie clock](https://www.kickstarter.com/projects/1989465642/zin18-the-new-nixie-tube-and-clocks/description)
  informed the tube-and-scale treatment.
- **Aircraft panel devices** — edgewise moving-coil meters, knurled rotary
  detents, push-to-test annunciators and tuning-eye indicators.

## Verification

With `./serve.sh 8081` running:

```bash
./game/build.sh
node tools/hud_e2e.mjs http://127.0.0.1:8081/
node tools/long_ascent_e2e.mjs http://127.0.0.1:8081/
node tools/orbit_e2e.mjs http://127.0.0.1:8081/
node tools/launch_e2e.mjs http://127.0.0.1:8081/
```

`hud_e2e.mjs` clicks the painted buttons at their recorded centres: scene
switch, camera keys, drift, quality, pause, hide/restore, launch, stage, abort,
orbit pilot, orbit map, engine burn, orbit exit, the flight result and its
continue key. It also switches the emulated display to DPR 2 and verifies that
the HUD bitmap matches the canvas backing resolution instead of being an
upscaled image. `long_ascent_e2e`, `orbit_e2e` and `launch_e2e` exercise engine
state, camera transitions, flight physics, orbit control, deep links and the
low-level input paths.

## Credits and licences

- **AkiNixie Number Font** — Chiaki Inari Shrine,
  [chiaki.ch](https://chiaki.ch/en/fonts/nixie), CC BY-SA 4.0. The WOFF2 is in
  `web/assets/fonts/AkiNixie.woff2`; attribution is in
  `web/assets/fonts/LICENSE-AkiNixie.txt`.
- **Barlow / Barlow Condensed** — Jeremy Tribby, SIL Open Font License 1.1
  (`web/assets/fonts/OFL-Barlow.txt`).
- **IBM Plex Mono** — IBM, SIL Open Font License 1.1
  (`web/assets/fonts/OFL-IBMPlexMono.txt`).
- All glass, metal, Nixie, gauge, knob and panel artwork is generated
  procedurally by the C++ HUD and the Pookoo Canvas2D code in this repository.
  No third-party UI imagery is loaded at runtime.
- This is an original game interface; it is not affiliated with or endorsed by
  Braun.
