// Long Ascent — Meridian Launch Complex: C++ application shell.
//
// Engine boot, camera rig and transitions, pointer/wheel/keyboard/touch input,
// the in-engine HUD state and action dispatch, and the window.__pookoo debug
// hook. The browser page contains only a WebGPU canvas, font loading and the
// Emscripten module loader; every visible control and readout is painted by
// game/ui/hud.hpp into Pookoo's WebGPU overlay pass.

#include <emscripten.h>
#include <emscripten/bind.h>
#include <emscripten/eventloop.h>
#include <emscripten/html5.h>
#include <emscripten/val.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "game/core/world_constants.hpp"
#include "game/flight/flight.hpp"
#include "game/flight/navball.hpp"
#include "game/objects/nerid_planet/nerid_planet.hpp"
#include "game/objects/rocket/rocket.hpp"
#include "game/scenes/meridian/meridian_scene.hpp"
#include "game/ui/hud.hpp"
#include "game/scenes/orbit/orbit_controller.hpp"
#include "game/scenes/orbit/orbit_scene.hpp"
#include "pookoo/canvas2d.hpp"
#include "pookoo/engine.hpp"
#include "pookoo/scene.hpp"

using emscripten::val;
using namespace pookoo;
using namespace game;

namespace {

// ---------------------------------------------------------------------------
// Formatting helpers (must match the JavaScript reference exactly)
// ---------------------------------------------------------------------------

std::string shadowLabel(int shadowMap) {
    if (shadowMap >= 4096) return "Shadow 4K";
    if (shadowMap >= 2048) return "Shadow 2K";
    return "Shadow 1K";
}

std::string qualityLabel(const std::string& name) {
    const QualityPreset* preset = qualityPreset(name);
    return preset ? preset->label : name;
}

val vecVal(const Vec3& v) {
    val arr = val::array();
    arr.call<void>("push", v.x);
    arr.call<void>("push", v.y);
    arr.call<void>("push", v.z);
    return arr;
}

val quatVal(const Quat& q) {
    val arr = val::array();
    arr.call<void>("push", q.x);
    arr.call<void>("push", q.y);
    arr.call<void>("push", q.z);
    arr.call<void>("push", q.w);
    return arr;
}

const CameraPreset* findPresetIn(const std::vector<CameraPreset>& presets, const std::string& id) {
    for (const CameraPreset& p : presets) {
        if (p.id == id) return &p;
    }
    return presets.empty() ? nullptr : &presets[0];
}

// ---------------------------------------------------------------------------
// Local-storage helpers. The JS reference wraps every access in try/catch;
// these window helpers do the same so a disabled storage never throws.
// ---------------------------------------------------------------------------

std::optional<std::string> storeGet(const char* key) {
    val fn = val::global("__pookooStoreGet");
    if (fn.isUndefined() || fn.isNull()) return std::nullopt;
    val r = fn(val(key));
    if (r.isNull() || r.isUndefined()) return std::nullopt;
    if (r.isString()) return r.as<std::string>();
    return val::global("String")(r).as<std::string>();
}

void storeSet(const char* key, const std::string& value) {
    val fn = val::global("__pookooStoreSet");
    if (fn.isUndefined() || fn.isNull()) return;
    fn(val(key), val(value));
}

bool prefersReducedMotion() {
    return EM_ASM_INT({
        try {
            return (window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches) ? 1 : 0;
        } catch (_) {
            return 0;
        }
    }) != 0;
}


bool isFlightHeldKey(const std::string& code) {
    return code == "KeyW" || code == "KeyS" || code == "KeyA" || code == "KeyD" ||
           code == "KeyQ" || code == "KeyE" || code == "ShiftLeft" || code == "ShiftRight" ||
           code == "ControlLeft" || code == "ControlRight";
}

bool isFlightDiscreteKey(const std::string& code) {
    return code == "Space" || code == "KeyT" || code == "KeyF" || code == "KeyR" ||
           code == "KeyZ" || code == "KeyX" || code == "Backspace" || code == "Escape" ||
           code == "KeyH" || code == "Comma" || code == "Period" || code == "KeyM" ||
           code == "Digit6";
}

bool isOrbitHeldKey(const std::string& code) {
    return code == "KeyW" || code == "KeyS" || code == "KeyA" || code == "KeyD" ||
           code == "KeyQ" || code == "KeyE" || code == "ShiftLeft" || code == "ShiftRight" ||
           code == "ControlLeft" || code == "ControlRight" ||
           code == "ArrowUp" || code == "ArrowDown" || code == "ArrowLeft" ||
           code == "ArrowRight";
}

bool isOrbitDiscreteKey(const std::string& code) {
    return code == "Space" || code == "KeyT" || code == "KeyF" || code == "KeyR" ||
           code == "KeyZ" || code == "KeyX" || code == "Comma" || code == "Period" ||
           code == "Backspace" || code == "Escape" || code == "KeyH" || code == "KeyM";
}

// ---------------------------------------------------------------------------
// Camera rig state
// ---------------------------------------------------------------------------

struct Rig {
    Vec3 target{0, 0, 0};
    float dist = 0.0f;
    float yaw = 0.0f;
    float pitch = 0.0f;
    float fovY = 42.0f;
    Vec3 drift{0.012f, 0.0045f, 0.05f};
};

struct Transition {
    Rig from;
    Rig to;
    float t = 0.0f;
    float duration = 1.65f;
    double startedAt = 0.0; // seconds, wall clock
};

Rig cloneRig(const Rig& r) { return r; }

Rig rigFromPreset(const CameraPreset& preset, float yOffset = 0.0f) {
    Rig r;
    const float dx = preset.position.x - preset.target.x;
    const float dy = preset.position.y - preset.target.y;
    const float dz = preset.position.z - preset.target.z;
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    r.target = preset.target;
    r.target.y += yOffset;
    r.dist = dist;
    r.yaw = std::atan2(dx, dz);
    r.pitch = std::asin(dy / dist);
    r.fovY = preset.fovY;
    r.drift = preset.drift;
    return r;
}

// The global map framing. OrbitScene has the same camera in its preset list;
// the Meridian map uses this shared framing so the projected ascent is shown
// around the same planet focus from the pad, every staging event and coast.
const CameraPreset& orbitMapCameraPreset() {
    static const CameraPreset preset{
        "map", "Map", "EARTH · ORBIT MAP", "The Complete Orbit",
        "APOAPSIS · PERIAPSIS · VEHICLE",
        "The full projected orbit around Earth, with the vehicle's attitude, apoapsis and periapsis marked.",
        {-400000.0f, -PLANET_RADIUS + 230000.0f, 2200000.0f},
        {-400000.0f, -PLANET_RADIUS, 0.0f}, 50.0f,
        {0.004f, 0.002f, 0.04f},
    };
    return preset;
}

float easeInOutCubic(float t) {
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f;
}

struct UserInput {
    float yaw = 0.0f;
    float pitch = 0.0f;
    float zoom = 1.0f;
};

// ---------------------------------------------------------------------------
// Application state
// ---------------------------------------------------------------------------

struct App;

// Emscripten HTML5 callbacks (defined after App).
bool mouseDownCb(int eventType, const EmscriptenMouseEvent* event, void* userData);
bool mouseMoveCb(int eventType, const EmscriptenMouseEvent* event, void* userData);
bool mouseUpCb(int eventType, const EmscriptenMouseEvent* event, void* userData);
bool wheelCb(int eventType, const EmscriptenWheelEvent* event, void* userData);
bool touchStartCb(int eventType, const EmscriptenTouchEvent* event, void* userData);
bool touchMoveCb(int eventType, const EmscriptenTouchEvent* event, void* userData);
bool touchEndCb(int eventType, const EmscriptenTouchEvent* event, void* userData);
bool touchCancelCb(int eventType, const EmscriptenTouchEvent* event, void* userData);
bool dblClickCb(int eventType, const EmscriptenMouseEvent* event, void* userData);
bool contextMenuCb(int eventType, const EmscriptenMouseEvent* event, void* userData);
bool keyDownCb(int eventType, const EmscriptenKeyboardEvent* event, void* userData);
bool keyUpCb(int eventType, const EmscriptenKeyboardEvent* event, void* userData);
bool blurCb(int eventType, const EmscriptenFocusEvent* event, void* userData);
bool focusCb(int eventType, const EmscriptenFocusEvent* event, void* userData);
bool visibilityCb(int eventType, const EmscriptenVisibilityChangeEvent* event, void* userData);

void assetPollCb(void* userData);

struct App {
    val doc_;

    // In-engine HUD. The WebGPU texture and all hit regions live in C++.
    Hud hud_;
    int hudCssW_ = 0;
    int hudCssH_ = 0;
    float hudPixelScale_ = 0.0f;

    // Engine and game.
    std::unique_ptr<Engine> engine_;
    std::unique_ptr<MeridianScene> meridian_;
    std::unique_ptr<OrbitScene> orbit_;
    Scene* scene_ = nullptr;
    RocketFlight* flight_ = nullptr;
    std::string sceneId_ = "meridian";

    bool ready_ = false;
    bool paused_ = false;
    bool windowFocused_ = true;
    bool pageVisible_ = true;
    bool autoCamera_ = true;
    bool flightMode_ = false;
    bool orbitControlMode_ = false;
    bool orbitMapMode_ = false;
    bool flightMapMode_ = false;
    bool resultOpen_ = false;
    bool resultSuccess_ = false;
    std::string resultDetail_;
    bool reduceMotion_ = false;
    bool debugLog_ = false;
    std::string qualityName_ = "high";

    // Camera.
    const CameraPreset* currentPreset_ = nullptr;
    bool hasRig_ = false;
    bool hudHidden_ = false;
    double pointerX_ = 0.0;
    double pointerY_ = 0.0;
    Rig rig_;
    Rig orbitMapReturnRig_;
    Rig flightMapReturnRig_;
    std::optional<Transition> transition_;
    double driftTime_ = 0.0;
    float driftWeight_ = 0.0f;
    UserInput user_;
    UserInput orbitMapReturnUser_;
    UserInput flightMapReturnUser_;
    const CameraPreset* flightMapReturnPreset_ = nullptr;
    Vec3 flightMapReturnCraftPos_{0.0f, 0.0f, 0.0f};
    float flightMapReturnDriftWeight_ = 0.0f;
    bool dragging_ = false;
    double dragX_ = 0.0;
    double dragY_ = 0.0;

    // In-engine notifications (wall-clock lifetimes, drawn by the HUD).
    std::string flightEventTitle_;
    std::string flightEventDetail_;
    std::string flightEventType_;
    double flightEventUntil_ = 0.0;
    std::string orbitEventTitle_;
    std::string orbitEventDetail_;
    std::string orbitEventType_;
    double orbitEventUntil_ = 0.0;
    std::string toastText_;
    double toastUntil_ = 0.0;

    // Deferred work.
    std::function<void()> pendingFrame_;

    // Flight input/UI throttles.
    std::unordered_set<std::string> flightKeys_;
    std::unordered_set<std::string> orbitKeys_;
    float orbitTargetOffsetY_ = 0.15f;

    // Boot.
    std::string bootStatus_ = "Awakening the renderer";
    float bootProgress_ = 0.0f;
    std::string bootSceneId_ = "meridian";
    std::string bootPresetId_ = "hero";
    int earthAssetTimer_ = 0;
    int earthAssetTicks_ = 0;
    val params_;

    // window.__pookoo hook.
    bool hookCreated_ = false;
    val hook_;
    val hookScene_;
    val hookEngine_;
    val hookSceneSky_;
    val hookSceneCamera_;
    val hookSceneEnvRoot_;
    val hookScenePlanetRoot_;
    val hookFlight_;
    val hookFlightParts_;
    val hookFlightBoosters_;
    val hookFlightCore_;
    val hookFlightUpper_;
    val hookFlightRoot_;
    val hookFlightFlags_;
    val hookOrbit_;

    App();

    // Interface state.
    void setLoader(const std::string& text, int pct);
    void toast(const std::string& message);
    const std::vector<CameraPreset>& presets() const;
    const CameraPreset* presetById(const std::string& id) const;
    MeridianScene* ensureMeridian();
    OrbitScene* ensureOrbit();
    OrbitPodController* orbitController() const;
    bool orbitActive() const { return sceneId_ == "orbit"; }
    void refreshSceneUi();
    void refreshHookPresets();
    void switchScene(const std::string& id, bool silent);
    void paintSceneCard(const CameraPreset* preset);
    void applyPresetToInterface(const CameraPreset* preset, bool animate);
    void announceSceneSelection(const CameraPreset* preset);
    void setPreset(const std::string& id, bool instant, bool silent);
    void setAutoCamera(bool on, bool silent);
    void setQuality(const std::string& name, bool silent);
    void cycleQuality();
    void setPaused(bool value, bool silent);
    void setHudHidden(bool hidden);
    void updateRenderPolicy();
    void refreshHud();
    void dispatchHud(const HudHit& hit);

    // Camera rig.
    void applyRig(const Rig& r);
    Rig displayRig();
    void cancelTransitionForControl();
    void resetView();
    void toggleFullscreen();

    // Flight mode.
    void syncFlightInput();
    void clearFlightKeys();
    void showFlightEvent(const std::string& title, const std::string& detail, const std::string& type);
    void hideFlightResult();
    void showFlightResult(const std::string& kind, const std::string& detail);
    void continueFlight();
    void handleFlightEvent(const FlightEvent& ev);
    void startFlightMode();
    void resetFlightMode();
    void updateFlightCamera(float dt);

    // Orbit control mode.
    void startOrbitControl();
    void stopOrbitControl();
    void toggleOrbitMap();
    bool mapViewActive() const;
    void toggleMeridianMap();
    void closeMeridianMap(bool restoreCamera);
    void syncOrbitInput();
    void clearOrbitKeys();
    void bindOrbitController();
    void showOrbitEvent(const std::string& title, const std::string& detail, const std::string& type);
    void handleOrbitEvent(const OrbitEvent& ev);
    float orbitViewYOffset() const;
    void syncOrbitFacade();

    // Frame/boot.
    void onEnginePreRender(float dt);
    void onEngineFrame(float dt);
    void showError(const std::string& message);
    void bootStart();
    void bootCheckGpuAndInit();
    bool earthAssetsReady();
    void awaitEarthAssetsThenBoot();
    void onEngineReady();
    void buildSceneStep();
    void fuelStep();
    void setSceneStep();
    void finalizeBootStep();
    void finishBoot();
    void nextFrame(std::function<void()> cb);

    // Hook support.
    void installHelpers();
    void createHook();
    val cameraVal();
    val infoVal();
    val flightStateVal();
    void createFlightFacade(val hook);
    void createOrbitFacade(val hook);
    void syncHookFacade();
    void debugFlightUpdate(double dt, double time);
    void debugFlightStage();
    void debugEngineSetPaused(bool paused);
    void debugSetSceneTime(double time);
    void wireUi();

};

// ---------------------------------------------------------------------------
// Document helpers
// ---------------------------------------------------------------------------

App::App() {
    doc_ = val::global("document");
}

// ---------------------------------------------------------------------------
// Interface state
// ---------------------------------------------------------------------------

void App::setLoader(const std::string& text, int pct) {
    bootStatus_ = text;
    bootProgress_ = clampf(float(pct) / 100.0f, 0.0f, 1.0f);
}

void App::toast(const std::string& message) {
    toastText_ = message;
    toastUntil_ = emscripten_get_now() + 1900.0;
    hud_.invalidate();
}

const std::vector<CameraPreset>& App::presets() const {
    if (sceneId_ == "orbit") {
        if (orbit_) return orbit_->cameraPresets();
    } else if (meridian_) {
        if (flightMapMode_) {
            // The launch-map framing joins the camera list only while it is
            // open, so the normal five Meridian tabs stay unchanged.
            static std::vector<CameraPreset> withMap;
            withMap = meridian_->cameraPresets();
            withMap.push_back(orbitMapCameraPreset());
            return withMap;
        }
        return meridian_->cameraPresets();
    }
    static const std::vector<CameraPreset> empty;
    return empty;
}

const CameraPreset* App::presetById(const std::string& id) const {
    return findPresetIn(presets(), id);
}

MeridianScene* App::ensureMeridian() {
    if (meridian_) return meridian_.get();
    try {
        meridian_ = std::make_unique<MeridianScene>();
    } catch (...) {
        meridian_.reset();
        return nullptr;
    }
    flight_ = &meridian_->flight();
    flight_->setEventCallback([this](const FlightEvent& ev) { this->handleFlightEvent(ev); });
    return meridian_.get();
}

OrbitScene* App::ensureOrbit() {
    if (orbit_) return orbit_.get();
    try {
        orbit_ = std::make_unique<OrbitScene>();
    } catch (...) {
        orbit_.reset();
        return nullptr;
    }
    bindOrbitController();
    return orbit_.get();
}

OrbitPodController* App::orbitController() const {
    return orbit_ ? &orbit_->controller() : nullptr;
}

float App::orbitViewYOffset() const {
    if (!orbitActive() || !orbit_) return 0.0f;
    if (currentPreset_ && currentPreset_->id == "map") return 0.0f;
    return orbit_->controller().altitude() - ORBIT_ALTITUDE;
}

void App::refreshHookPresets() {
    if (!hookCreated_ || hook_.isNull() || hook_.isUndefined()) return;
    val list = val::array();
    for (const CameraPreset& p : presets()) {
        val o = val::object();
        o.set("id", p.id);
        o.set("label", p.label);
        o.set("kicker", p.kicker);
        o.set("title", p.title);
        o.set("badge", p.badge);
        o.set("subtitle", p.subtitle);
        o.set("position", vecVal(p.position));
        o.set("target", vecVal(p.target));
        o.set("fovY", p.fovY);
        o.set("drift", vecVal(p.drift));
        list.call<void>("push", o);
    }
    hook_.set("presets", list);
    hook_.set("sceneId", sceneId_);
}

void App::refreshSceneUi() {
    const bool orbit = orbitActive();
    doc_.set("title", orbit ? std::string("Long Ascent \xE2\x80\x94 Rocket Pod in Orbit")
                            : std::string("Long Ascent \xE2\x80\x94 Meridian Launch Complex"));
    refreshHookPresets();
    hud_.invalidate();
}

void App::applyPresetToInterface(const CameraPreset* preset, bool animate) {
    (void)animate;
    if (!preset) return;
    currentPreset_ = preset;
    if (orbitActive() && orbit_) orbit_->setMapView(preset->id == "map");
    hud_.invalidate();
}

void App::announceSceneSelection(const CameraPreset* preset) {
    // No toast for camera changes; the scene card carries the narrative.
    if (debugLog_ && preset) {
        val::global("console").call<void>("log", std::string("[Long Ascent] camera \xE2\x86\x92"), preset->id);
    }
}

void App::setPreset(const std::string& id, bool instant, bool silent) {
    if (orbitControlMode_) return;
    if (!orbitActive() && id == "map") {
        if (flightMapMode_) closeMeridianMap(true);
        else toggleMeridianMap();
        return;
    }
    if (flightMapMode_) closeMeridianMap(true);
    const CameraPreset* preset = presetById(id);
    if (!preset) return;
    applyPresetToInterface(preset, !instant);
    if (!silent) announceSceneSelection(preset);
    user_.yaw = 0.0f;
    user_.pitch = 0.0f;
    user_.zoom = 1.0f;
    dragging_ = false;
    if (!hasRig_) {
        rig_ = rigFromPreset(*preset, orbitViewYOffset());
        transition_.reset();
        return;
    }
    if (instant) {
        rig_ = rigFromPreset(*preset, orbitViewYOffset());
        transition_.reset();
        driftTime_ = 0.0;
        driftWeight_ = autoCamera_ ? 1.0f : 0.0f;
        applyRig(displayRig());
        return;
    }
    const Rig from = displayRig();
    Rig to = rigFromPreset(*preset, orbitViewYOffset());
    // Take the shortest way around the target so the camera never spins 300°.
    to.yaw += static_cast<float>(std::round((from.yaw - to.yaw) / TAU)) * TAU;
    Transition tr;
    tr.from = from;
    tr.to = to;
    tr.t = 0.0f;
    tr.duration = 1.65f;
    tr.startedAt = emscripten_get_now() / 1000.0;
    transition_ = tr;
    rig_ = cloneRig(to);
    driftTime_ = 0.0;
    driftWeight_ = 0.0f;
}

void App::switchScene(const std::string& id, bool silent) {
    if (!ready_ || !engine_ || flightMode_ || orbitControlMode_) return;
    if (flightMapMode_) closeMeridianMap(true);
    const std::string next = id == "orbit" ? "orbit" : "meridian";
    if (next == sceneId_) return;
    if (next == "orbit") {
        if (!ensureOrbit()) {
            toast("Orbit scene unavailable");
            return;
        }
    } else {
        MeridianScene* meridian = ensureMeridian();
        if (!meridian) {
            toast("Meridian scene unavailable");
            return;
        }
        if (flight_) flight_->reset();
        Scene& meridianScene = meridian->scene();
        meridianScene.camera.near = 0.25f;
        meridianScene.camera.far = 45000.0f;
    }

    sceneId_ = next;
    scene_ = next == "orbit" ? &orbit_->scene() : &meridian_->scene();
    // Upload the incoming scene's meshes, particles and environment bake.
    engine_->setScene(scene_);

    const CameraPreset* preset = presetById(next == "orbit" ? "orbit" : "hero");
    currentPreset_ = preset;
    rig_ = rigFromPreset(*preset, orbitViewYOffset());
    hasRig_ = true;
    transition_.reset();
    driftTime_ = 0.0;
    driftWeight_ = autoCamera_ ? 1.0f : 0.0f;
    user_ = UserInput{};
    dragging_ = false;
    applyPresetToInterface(preset, false);
    refreshSceneUi();
    applyRig(displayRig());
    syncHookFacade();
    if (!silent) toast(next == "orbit" ? "Entering orbit" : "Returning to Meridian");
}

void App::setAutoCamera(bool on, bool silent) {
    autoCamera_ = on;
    storeSet("auto", autoCamera_ ? "1" : "0");
    if (autoCamera_) driftTime_ = 0.0;
    hud_.invalidate();
    if (!silent) toast(autoCamera_ ? "Camera drift on" : "Camera drift off");
}

void App::setQuality(const std::string& name, bool silent) {
    if (!qualityPreset(name) || !engine_) return;
    qualityName_ = name;
    const std::string label = qualityLabel(name);
    engine_->setQuality(name);
    storeSet("quality", name);
    hud_.invalidate();
    if (!silent) toast("Graphics \xC2\xB7 " + label);
}

void App::cycleQuality() {
    static const char* kQualityOrder[] = {"high", "balanced", "performance", "cinematic"};
    int idx = -1;
    for (int i = 0; i < 4; i++) {
        if (qualityName_ == kQualityOrder[i]) idx = i;
    }
    const std::string next = kQualityOrder[(idx + 1) % 4];
    setQuality(next, false);
}

void App::setPaused(bool value, bool silent) {
    paused_ = value;
    if (engine_) engine_->setPaused(paused_);
    hud_.invalidate();
    if (!silent) toast(paused_ ? "Scene time held" : "Scene time resumed");
}

void App::setHudHidden(bool hidden) {
    hudHidden_ = hidden;
    hud_.invalidate();
}

void App::updateRenderPolicy() {
    if (engine_) engine_->setRenderingEnabled(windowFocused_ && pageVisible_);
}

void App::dispatchHud(const HudHit& hit) {
    if (hit.action == HudAction::None) return;
    switch (hit.action) {
        case HudAction::SceneMeridian:
            switchScene("meridian", false);
            break;
        case HudAction::SceneOrbit:
            switchScene("orbit", false);
            break;
        case HudAction::Auto:
            setAutoCamera(!autoCamera_, false);
            break;
        case HudAction::Quality:
            cycleQuality();
            break;
        case HudAction::Pause:
            setPaused(!paused_, false);
            break;
        case HudAction::Fullscreen:
            toggleFullscreen();
            break;
        case HudAction::HideHud:
            setHudHidden(true);
            break;
        case HudAction::RestoreHud:
            setHudHidden(false);
            break;
        case HudAction::Launch:
            startFlightMode();
            break;
        case HudAction::OrbitPilot:
            startOrbitControl();
            break;
        case HudAction::CameraPreset: {
            const std::vector<CameraPreset>& list = presets();
            if (hit.param >= 0 && hit.param < int(list.size())) setPreset(list[size_t(hit.param)].id, false, false);
            break;
        }
        case HudAction::Stage:
            if (flight_ && flightMode_) flight_->stage();
            break;
        case HudAction::Abort:
            resetFlightMode();
            break;
        case HudAction::ContinueFlight:
            continueFlight();
            break;
        case HudAction::ReturnToPad:
            resetFlightMode();
            break;
        case HudAction::OrbitExit:
            stopOrbitControl();
            break;
        case HudAction::OrbitBurn: {
            OrbitPodController* controller = orbitController();
            if (controller && orbitControlMode_) controller->toggleEngine();
            break;
        }
        case HudAction::OrbitMap:
            toggleOrbitMap();
            break;
        case HudAction::None:
            break;
    }
    hud_.invalidate();
    syncHookFacade();
}

void App::refreshHud() {
    if (!engine_ || !engine_->ready()) return;
    const Engine::Size& size = engine_->size();
    const int cssW = std::max(2, int(std::lround(double(size.outputWidth) / std::max(0.5, double(size.dpr)))));
    const int cssH = std::max(2, int(std::lround(double(size.outputHeight) / std::max(0.5, double(size.dpr)))));
    // Paint the HUD in the canvas's own device pixels. The layout is still
    // authored in CSS pixels (Hud::Impl::draw applies this scalar as a
    // Canvas2D transform), so a Retina/HiDPI display gets the same physical
    // text size at its native resolution instead of an upscaled bitmap.
    // The caps are safety limits only: 8192 is the WebGPU guaranteed minimum
    // texture dimension, and 16M RGBA pixels bounds the readback/upload cost.
    float uiScale = std::max(0.5f, float(double(size.outputWidth) / double(cssW)));
    constexpr double kMaxHudPixels = 16000000.0;
    constexpr double kMaxHudDimension = 8192.0;
    const double longestCss = double(std::max(cssW, cssH));
    if (longestCss * double(uiScale) > kMaxHudDimension) {
        uiScale = float(kMaxHudDimension / longestCss);
    }
    const double uiPixels = double(cssW) * double(cssH) * double(uiScale) * double(uiScale);
    if (uiPixels > kMaxHudPixels) uiScale = float(std::sqrt(kMaxHudPixels / (double(cssW) * double(cssH))));
    if (cssW != hudCssW_ || cssH != hudCssH_ || std::fabs(uiScale - hudPixelScale_) > 0.001f) {
        hud_.resize(cssW, cssH, uiScale);
        hudCssW_ = cssW;
        hudCssH_ = cssH;
        hudPixelScale_ = uiScale;
    }

    HudFrame frame;
    frame.width = cssW;
    frame.height = cssH;
    frame.nowMs = emscripten_get_now();
    frame.sceneTime = scene_ ? scene_->time : 0.0f;
    frame.ready = ready_;
    frame.paused = paused_;
    frame.autoCamera = autoCamera_;
    frame.flightMode = flightMode_;
    frame.orbitControlMode = orbitControlMode_;
    frame.orbitMapMode = mapViewActive();
    frame.resultOpen = resultOpen_;
    frame.resultSuccess = resultSuccess_;
    frame.resultDetail = resultDetail_;
    frame.hudHidden = hudHidden_;
    frame.sceneId = sceneId_;
    frame.statusLabel = paused_ ? std::string("Held")
        : (flightMode_ ? std::string("Flight") : (orbitControlMode_ ? std::string("Piloting") : std::string("Live")));
    frame.qualityLabel = qualityLabel(qualityName_);
    frame.currentPreset = currentPreset_;
    frame.presets = &presets();
    frame.orbit = orbitController();
    frame.hasFlight = flight_ != nullptr;
    if (flight_) {
        frame.flight = flight_->getHudState();
        frame.attitude = flight_->getAttitudeInfo();
        frame.summary = flight_->getSummary();
        frame.navball = flight_->getNavballState();
        frame.spaceMode = frame.flight.altitude >= 70000.0f || frame.flight.spaceReached;
    }
    const double now = frame.nowMs;
    auto noticeAlpha = [now](double until) -> float {
        const double remaining = until - now;
        if (remaining <= 0.0) return 0.0f;
        return float(std::min(1.0, remaining / 320.0));
    };
    frame.flightEventTitle = flightEventTitle_;
    frame.flightEventDetail = flightEventDetail_;
    frame.flightEventType = flightEventType_;
    frame.flightEventAlpha = noticeAlpha(flightEventUntil_);
    frame.orbitEventTitle = orbitEventTitle_;
    frame.orbitEventDetail = orbitEventDetail_;
    frame.orbitEventType = orbitEventType_;
    frame.orbitEventAlpha = noticeAlpha(orbitEventUntil_);
    frame.toastText = toastText_;
    frame.toastAlpha = noticeAlpha(toastUntil_);
    frame.booting = false;
    frame.fps = engine_->telemetry().fps;
    frame.pixelWidth = size.outputWidth;
    frame.pixelHeight = size.outputHeight;
    if (Renderer* renderer = engine_->renderer()) {
        frame.triangles = renderer->stats().triangles;
        frame.shadowLabel = shadowLabel(static_cast<int>(renderer->shadowSize()));
        if (hud_.update(frame, frame.nowMs)) {
            renderer->setUiImage(hud_.pixels().data(), hud_.textureWidth(), hud_.textureHeight());
            renderer->setUiVisible(true);
        }
    }
}

// ---------------------------------------------------------------------------
// Camera rig
// ---------------------------------------------------------------------------

void App::applyRig(const Rig& r) {
    if (!engine_ || !scene_) return;
    const float cp = std::cos(r.pitch);
    Vec3 pos;
    pos.x = r.target.x + r.dist * cp * std::sin(r.yaw);
    pos.y = r.target.y + r.dist * std::sin(r.pitch);
    pos.z = r.target.z + r.dist * cp * std::cos(r.yaw);
    const bool clamped = pos.y < 1.25f;
    if (clamped) pos.y = 1.25f;
    scene_->camera.setPose(pos, r.target, r.fovY);
    if (clamped) {
        // The ground guard moved the eye off the rig direction; let the
        // target-based look-at define the view.
        scene_->camera.clearViewForward();
    } else {
        // Derive the orientation from the rig angles instead of subtracting
        // the eye and target world positions; see PerspectiveCamera::update.
        scene_->camera.setViewForward(Vec3{-cp * std::sin(r.yaw), -std::sin(r.pitch),
                                           -cp * std::cos(r.yaw)});
    }
}

Rig App::displayRig() {
    Rig r; // drift defaults to [0.012, 0.0045, 0.05], matching cloneRig(cur) in JS
    if (transition_) {
        const Transition& tr = *transition_;
        const float e = easeInOutCubic(clampf(tr.t / tr.duration, 0.0f, 1.0f));
        r.target = {lerpf(tr.from.target.x, tr.to.target.x, e),
                    lerpf(tr.from.target.y, tr.to.target.y, e),
                    lerpf(tr.from.target.z, tr.to.target.z, e)};
        r.dist = lerpf(tr.from.dist, tr.to.dist, e);
        r.yaw = lerpf(tr.from.yaw, tr.to.yaw, e);
        r.pitch = lerpf(tr.from.pitch, tr.to.pitch, e);
        r.fovY = lerpf(tr.from.fovY, tr.to.fovY, e);
        return r;
    }
    const Rig& base = rig_;
    const Vec3 d = base.drift;
    const float w = driftWeight_;
    const float ph = static_cast<float>(driftTime_ * d.z);
    r.target.x = base.target.x + std::sin(ph * 0.5f + 0.3f) * 0.14f * w;
    r.target.y = base.target.y + std::sin(ph * 0.37f + 1.1f) * 0.07f * w;
    r.target.z = base.target.z;
    r.dist = base.dist * (1.0f + std::sin(ph * 0.6f + 0.4f) * 0.012f * w);
    r.yaw = base.yaw + std::sin(ph) * d.x * w;
    r.pitch = base.pitch + std::sin(ph * 0.73f + 1.2f) * d.y * w;
    r.fovY = base.fovY;
    r.yaw += user_.yaw;
    r.pitch += user_.pitch;
    r.dist *= user_.zoom;
    const float minPitch = std::asin(clampf((1.35f - r.target.y) / std::max(r.dist, 1.0f), -0.985f, 0.985f));
    r.pitch = clampf(r.pitch, minPitch, 1.4f);
    return r;
}

void App::cancelTransitionForControl() {
    if (!transition_) return;
    const Rig cur = displayRig();
    transition_.reset();
    rig_ = cloneRig(cur);
    rig_.fovY = cur.fovY;
    driftTime_ = 0.0;
    driftWeight_ = 0.0f;
}

void App::resetView() {
    cancelTransitionForControl();
    user_.yaw = 0.0f;
    user_.pitch = 0.0f;
    user_.zoom = 1.0f;
    toast("View reset");
}

void App::toggleFullscreen() {
    EM_ASM({
        try {
            if (!document.fullscreenElement) {
                const el = document.documentElement;
                if (el && el.requestFullscreen) {
                    const p = el.requestFullscreen();
                    if (p && p.catch) p.catch(function () {});
                }
            } else if (document.exitFullscreen) {
                const p = document.exitFullscreen();
                if (p && p.catch) p.catch(function () {});
            }
        } catch (_) {}
    });
}

// ---------------------------------------------------------------------------
// Manual launch mode
// ---------------------------------------------------------------------------

void App::syncFlightInput() {
    if (!flight_ || !flightMode_) return;
    auto held = [this](const char* code) { return flightKeys_.find(code) != flightKeys_.end(); };
    const float pitch = (held("KeyW") ? 1.0f : 0.0f) - (held("KeyS") ? 1.0f : 0.0f);
    const float yaw = (held("KeyD") ? 1.0f : 0.0f) - (held("KeyA") ? 1.0f : 0.0f);
    const float roll = (held("KeyE") ? 1.0f : 0.0f) - (held("KeyQ") ? 1.0f : 0.0f);
    flight_->setAttitudeInput(pitch, yaw, roll);
    flight_->setThrottleInput(held("ShiftLeft") || held("ShiftRight"), held("ControlLeft") || held("ControlRight"));
}

void App::clearFlightKeys() {
    flightKeys_.clear();
    if (flight_) {
        flight_->setAttitudeInput(0.0f, 0.0f, 0.0f);
        flight_->setThrottleInput(false, false);
    }
}

void App::showFlightEvent(const std::string& title, const std::string& detail, const std::string& type) {
    flightEventTitle_ = title;
    flightEventDetail_ = detail;
    flightEventType_ = type;
    flightEventUntil_ = emscripten_get_now() + 3000.0;
    hud_.invalidate();
}

void App::hideFlightResult() {
    resultOpen_ = false;
    resultSuccess_ = false;
    resultDetail_.clear();
    hud_.invalidate();
}

void App::showFlightResult(const std::string& kind, const std::string& detail) {
    if (!flight_) return;
    const bool success = kind == "success";
    resultOpen_ = true;
    resultSuccess_ = success;
    resultDetail_ = detail;
    if (hudHidden_) setHudHidden(false);
    if (!paused_) setPaused(true, true);
    hud_.invalidate();
}

void App::continueFlight() {
    hideFlightResult();
    if (paused_) setPaused(false, true);
}

void App::handleFlightEvent(const FlightEvent& ev) {
    if (ev.type == "sas") return;
    const std::string type = ev.type.empty() ? std::string("info") : ev.type;
    showFlightEvent(ev.title, ev.detail, type);
    if (ev.type == "space") showFlightResult("success", "");
    else if (ev.type == "crash") showFlightResult("crash", ev.detail);
}

void App::startFlightMode() {
    if (!ready_ || !engine_ || !scene_ || !flight_ || flightMode_ || orbitActive()) return;
    if (flightMapMode_) closeMeridianMap(true);
    flightMode_ = true;
    resultOpen_ = false;
    resultSuccess_ = false;
    resultDetail_.clear();
    flight_->begin();
    if (paused_) setPaused(false, true);
    flightKeys_.clear();
    syncFlightInput();
    flightEventUntil_ = 0.0;
    hideFlightResult();

    // Cut to a tracking camera around the stack. Mouse orbit and wheel zoom
    // continue to work from here.
    rig_.target = flight_->pos;
    rig_.dist = 116.0f;
    rig_.yaw = 0.32f;
    rig_.pitch = 0.05f;
    rig_.fovY = 50.0f;
    rig_.drift = Vec3{0.0f, 0.0f, 0.0f};
    hasRig_ = true;
    transition_.reset();
    driftTime_ = 0.0;
    driftWeight_ = 0.0f;
    user_ = UserInput{};
    applyRig(displayRig());
    showFlightEvent("LAUNCH CONTROL", "Press SPACE to ignite stage 1", "info");
    hud_.invalidate();
    syncHookFacade();
}

void App::resetFlightMode() {
    if (!flightMode_) return;
    if (flightMapMode_) closeMeridianMap(true);
    if (flight_) flight_->reset();
    flightMode_ = false;
    clearFlightKeys();
    flightEventUntil_ = 0.0;
    hideFlightResult();
    if (paused_) setPaused(false, true);
    const CameraPreset* preset = currentPreset_ ? currentPreset_ : presetById("hero");
    applyPresetToInterface(preset, false);
    rig_ = rigFromPreset(*preset, orbitViewYOffset());
    hasRig_ = true;
    transition_.reset();
    driftTime_ = 0.0;
    driftWeight_ = autoCamera_ ? 1.0f : 0.0f;
    user_ = UserInput{};
    if (scene_) scene_->camera.near = 0.25f;
    applyRig(displayRig());
    hud_.invalidate();
    syncHookFacade();
}

// ---------------------------------------------------------------------------
// Orbit pod control mode
// ---------------------------------------------------------------------------

void App::bindOrbitController() {
    if (!orbit_) return;
    orbit_->controller().setEventCallback([this](const OrbitEvent& ev) {
        this->handleOrbitEvent(ev);
    });
}

void App::clearOrbitKeys() {
    orbitKeys_.clear();
    if (OrbitPodController* controller = orbitController()) {
        controller->setAttitudeInput(0.0f, 0.0f, 0.0f);
        controller->setThrottleInput(false, false);
        controller->setTranslateInput(0.0f, 0.0f, 0.0f);
    }
}

void App::syncOrbitInput() {
    if (!orbitControlMode_) return;
    OrbitPodController* controller = orbitController();
    if (!controller) return;
    auto held = [this](const char* code) { return orbitKeys_.find(code) != orbitKeys_.end(); };
    const float pitch = (held("KeyW") ? 1.0f : 0.0f) - (held("KeyS") ? 1.0f : 0.0f);
    const float yaw = (held("KeyD") ? 1.0f : 0.0f) - (held("KeyA") ? 1.0f : 0.0f);
    const float roll = (held("KeyE") ? 1.0f : 0.0f) - (held("KeyQ") ? 1.0f : 0.0f);
    controller->setAttitudeInput(pitch, yaw, roll);
    controller->setThrottleInput(held("ShiftLeft") || held("ShiftRight"),
                                 held("ControlLeft") || held("ControlRight"));
    const float forward = (held("ArrowUp") ? 1.0f : 0.0f) - (held("ArrowDown") ? 1.0f : 0.0f);
    const float right = (held("ArrowRight") ? 1.0f : 0.0f) - (held("ArrowLeft") ? 1.0f : 0.0f);
    controller->setTranslateInput(forward, right, 0.0f);
}

void App::startOrbitControl() {
    OrbitPodController* controller = orbitController();
    if (!ready_ || !engine_ || !orbitActive() || !controller || orbitControlMode_ || flightMode_) return;
    bindOrbitController();
    cancelTransitionForControl();
    const CameraPreset* preset = currentPreset_;
    if (!preset || !presetById(preset->id) || preset->id == "map") preset = presetById("orbit");
    if (!preset) return;
    currentPreset_ = preset;
    orbitMapMode_ = false;
    if (orbit_) orbit_->setMapView(false);
    rig_ = rigFromPreset(*preset, orbitViewYOffset());
    // The pod turns prograde and shows its full solar-wing span in control
    // mode, so pull the camera back to a framing that keeps both wings clear.
    rig_.dist = std::max(rig_.dist, 26.0f);
    orbitTargetOffsetY_ = rig_.target.y - controller->altitude();
    rig_.target.x = 0.0f;
    rig_.target.z = 0.0f;
    user_ = UserInput{};
    hasRig_ = true;

    orbitControlMode_ = true;
    controller->setActive(true);
    orbitKeys_.clear();
    syncOrbitInput();
    orbitEventUntil_ = 0.0;
    if (paused_) setPaused(false, true);

    transition_.reset();
    driftTime_ = 0.0;
    driftWeight_ = 0.0f;
    applyRig(displayRig());
    showOrbitEvent("ORBITAL CONTROL", "SAS holds prograde \xC2\xB7 SPACE ignites the main engine", "orbit");
    hud_.invalidate();
    syncHookFacade();
}

void App::stopOrbitControl() {
    OrbitPodController* controller = orbitController();
    if (!orbitControlMode_ || !controller) return;
    controller->setActive(false);
    orbitControlMode_ = false;
    orbitMapMode_ = false;
    if (orbit_) orbit_->setMapView(false);
    clearOrbitKeys();
    orbitEventUntil_ = 0.0;
    if (paused_) setPaused(false, true);
    const CameraPreset* preset = currentPreset_;
    if (!preset || !presetById(preset->id)) preset = presetById("orbit");
    if (preset) {
        applyPresetToInterface(preset, false);
        rig_ = rigFromPreset(*preset, orbitViewYOffset());
        hasRig_ = true;
        transition_.reset();
        driftTime_ = 0.0;
        driftWeight_ = autoCamera_ ? 1.0f : 0.0f;
        user_ = UserInput{};
        applyRig(displayRig());
    }
    hud_.invalidate();
    syncHookFacade();
}

bool App::mapViewActive() const {
    return orbitMapMode_ || flightMapMode_ ||
           (orbitActive() && currentPreset_ && currentPreset_->id == "map");
}

void App::toggleOrbitMap() {
    if (!ready_ || !engine_ || !scene_) return;
    if (!orbitActive()) {
        toggleMeridianMap();
        return;
    }
    if (!orbit_ || !orbitActive() || flightMode_) return;
    OrbitPodController* controller = orbitController();
    if (!controller) return;
    if (orbitControlMode_) {
        if (!orbitMapMode_) {
            const CameraPreset* mapPreset = presetById("map");
            if (!mapPreset) return;
            orbitMapReturnRig_ = rig_;
            orbitMapReturnUser_ = user_;
            rig_ = rigFromPreset(*mapPreset, 0.0f);
            user_ = UserInput{};
            hasRig_ = true;
            transition_.reset();
            driftTime_ = 0.0;
            driftWeight_ = 0.0f;
            orbitMapMode_ = true;
            orbit_->setMapView(true);
            applyRig(displayRig());
            orbit_->syncOrbitMap();
            showOrbitEvent("ORBIT MAP", "Full orbital track \xC2\xB7 M returns to the pod", "orbit");
        } else {
            orbitMapMode_ = false;
            orbit_->setMapView(false);
            rig_ = orbitMapReturnRig_;
            user_ = orbitMapReturnUser_;
            hasRig_ = true;
            applyRig(displayRig());
            orbit_->syncOrbitMap();
        }
        syncHookFacade();
        return;
    }
    const bool map = currentPreset_ && currentPreset_->id == "map";
    setPreset(map ? "orbit" : "map", false, false);
}

void App::toggleMeridianMap() {
    if (!meridian_ || !flight_) return;
    if (!flightMapMode_) {
        if (transition_) cancelTransitionForControl();
        flightMapReturnRig_ = rig_;
        flightMapReturnUser_ = user_;
        flightMapReturnPreset_ = currentPreset_;
        flightMapReturnCraftPos_ = flight_->pos;
        flightMapReturnDriftWeight_ = driftWeight_;
        const CameraPreset& mapPreset = orbitMapCameraPreset();
        rig_ = rigFromPreset(mapPreset, 0.0f);
        user_ = UserInput{};
        hasRig_ = true;
        transition_.reset();
        driftTime_ = 0.0;
        driftWeight_ = 0.0f;
        flightMapMode_ = true;
        currentPreset_ = &mapPreset;
        meridian_->setMapView(true);
        applyRig(displayRig());
        meridian_->syncOrbitMap();
        if (flightMode_) {
            showFlightEvent("ORBIT MAP", "Projected ascent orbit \xC2\xB7 M returns to the vehicle", "info");
        } else {
            toast("Orbit map");
        }
    } else {
        closeMeridianMap(true);
    }
    refreshHookPresets();
    hud_.invalidate();
    syncHookFacade();
}

void App::closeMeridianMap(bool restoreCamera) {
    if (!flightMapMode_) return;
    flightMapMode_ = false;
    if (meridian_) meridian_->setMapView(false);
    if (restoreCamera && flightMapReturnPreset_) {
        currentPreset_ = flightMapReturnPreset_;
        rig_ = flightMapReturnRig_;
        user_ = flightMapReturnUser_;
        hasRig_ = true;
        transition_.reset();
        driftTime_ = 0.0;
        driftWeight_ = flightMapReturnDriftWeight_;
        // The simulation keeps running behind the map. Re-centre the saved
        // tracking rig on wherever the vehicle has moved in the meantime.
        if (flightMode_ && flight_) {
            rig_.target = v3Add(rig_.target, v3Sub(flight_->pos, flightMapReturnCraftPos_));
        }
        applyRig(displayRig());
        if (meridian_) meridian_->syncOrbitMap();
    }
    refreshHookPresets();
    hud_.invalidate();
    syncHookFacade();
}

void App::showOrbitEvent(const std::string& title, const std::string& detail, const std::string& type) {
    orbitEventTitle_ = title;
    orbitEventDetail_ = detail;
    orbitEventType_ = type;
    orbitEventUntil_ = emscripten_get_now() + 2800.0;
    hud_.invalidate();
}

void App::handleOrbitEvent(const OrbitEvent& ev) {
    if (ev.type == "sas" || ev.type == "rcs") return;
    showOrbitEvent(ev.title, ev.detail, ev.type);
}

// ---------------------------------------------------------------------------
// Frame callback (runs after the engine has rendered the frame)
// ---------------------------------------------------------------------------

void App::updateFlightCamera(float dt) {
    // Smoothly carry the camera target with the stack. Staging moves the
    // centre of mass upward, and this follow filter keeps that from snapping.
    const float k = 1.0f - std::exp(-std::min(dt, 0.1f) * 13.0f);
    // Feed velocity forward so the camera does not lag hundreds of metres
    // behind the rocket at orbital speeds; the residual filter absorbs the
    // small jump when staging moves the centre of mass.
    rig_.target.x += flight_->vel.x * dt;
    rig_.target.y += flight_->vel.y * dt;
    rig_.target.z += flight_->vel.z * dt;
    rig_.target.x += (flight_->pos.x - rig_.target.x) * k;
    rig_.target.y += (flight_->pos.y - rig_.target.y) * k;
    rig_.target.z += (flight_->pos.z - rig_.target.z) * k;
    // Tighten the near plane as the vehicle climbs. The flight camera stays
    // at least ~64 m from the stack, so this does not clip the rocket, and
    // the extra depth precision keeps distant shorelines and sea from
    // z-fighting while the camera moves at speed.
    scene_->camera.near = std::min(20.0f, std::max(0.25f, 0.25f + flight_->altitude * 0.012f));
    applyRig(displayRig());
}

void App::onEnginePreRender(float dt) {
    if (!ready_ || !scene_) return;
    if (flightMode_ && flight_) {
        // GameScene owns the engine scene.onUpdate callback and runs the
        // flight physics there before rendering. Pose the tracking camera
        // after that update so the vehicle and its follow target are rendered
        // from the same simulation state.
        if (!paused_ && !flightMapMode_) updateFlightCamera(dt);
        if (flightMapMode_ && meridian_) {
            scene_->camera.near = 10.0f;
            scene_->camera.far = 8000000.0f;
            applyRig(displayRig());
            meridian_->syncOrbitMap();
        }
        return;
    }
    if (flightMapMode_ && meridian_) {
        // Pre-launch map: the same planet framing as the in-flight map, applied
        // after the Meridian scene has updated for this frame.
        scene_->camera.near = 10.0f;
        scene_->camera.far = 8000000.0f;
        applyRig(displayRig());
        meridian_->syncOrbitMap();
        return;
    }
    if (orbitControlMode_) {
        if (OrbitPodController* controller = orbitController()) {
            if (!orbitMapMode_) rig_.target.y = controller->altitude() + orbitTargetOffsetY_;
            applyRig(displayRig());
            if (orbitMapMode_ && orbit_) orbit_->syncOrbitMap();
            return;
        }
    }
    if (transition_) {
        // Camera moves are wall-clock timed so a momentary frame-rate dip never
        // stretches a 1.65 s fly-through into a multi-second crawl.
        transition_->t = static_cast<float>(emscripten_get_now() / 1000.0 - transition_->startedAt);
        if (transition_->t >= transition_->duration) {
            rig_ = cloneRig(transition_->to);
            rig_.fovY = transition_->to.fovY;
            transition_.reset();
            driftTime_ = 0.0;
            driftWeight_ = 0.0f;
        }
    } else if (!paused_) {
        driftTime_ += dt;
    }
    const float targetWeight = autoCamera_ ? 1.0f : 0.0f;
    driftWeight_ += (targetWeight - driftWeight_) * std::min(1.0f, dt * 3.6f);
    if (std::fabs(targetWeight - driftWeight_) < 0.001f) driftWeight_ = targetWeight;
    applyRig(displayRig());
    if (orbitActive() && orbit_ && orbit_->mapView()) orbit_->syncOrbitMap();
}

void App::onEngineFrame(float dt) {
    (void)dt;
    if (!ready_ || !scene_) return;
    if (!hookScene_.isUndefined() && !hookScene_.isNull()) {
        hookScene_.set("time", static_cast<double>(scene_->time));
    }
    if (engine_ && !engine_->renderingEnabled()) {
        syncHookFacade();
        return;
    }
    refreshHud();
    syncHookFacade();
}

// ---------------------------------------------------------------------------
// Errors
// ---------------------------------------------------------------------------

void App::showError(const std::string& message) {
    val::global("console").call<void>("error", std::string("[Long Ascent] fatal:"), message);
    ready_ = false;
    if (!hook_.isNull() && !hook_.isUndefined()) hook_.set("error", message);
    // There is no DOM error panel by design. The page shell is only a canvas;
    // a WebGPU-less browser gets a native message and the console log.
    val::global("window").call<void>("alert", message.empty() ? std::string("Long Ascent could not start.") : message);
}

// ---------------------------------------------------------------------------
// Input state helpers
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Boot
// ---------------------------------------------------------------------------

void App::nextFrame(std::function<void()> cb) {
    pendingFrame_ = std::move(cb);
    emscripten_request_animation_frame([](double, void* userData) -> bool {
        App* app = static_cast<App*>(userData);
        if (app && app->pendingFrame_) {
            std::function<void()> fn = std::move(app->pendingFrame_);
            app->pendingFrame_ = nullptr;
            fn();
        }
        return false;
    }, this);
}

std::optional<std::string> paramGet(const val& params, const char* name) {
    if (params.isUndefined() || params.isNull()) return std::nullopt;
    val v = params.call<val>("get", std::string(name));
    if (v.isNull() || v.isUndefined()) return std::nullopt;
    return v.as<std::string>();
}

void App::bootStart() {
    params_ = val::global("URLSearchParams").new_(val::global("window")["location"]["search"]);
    reduceMotion_ = prefersReducedMotion();
    const std::optional<std::string> debugParam = paramGet(params_, "debug");
    debugLog_ = debugParam.has_value() && !debugParam->empty();
    const std::optional<std::string> urlScene = paramGet(params_, "scene");
    sceneId_ = (urlScene && *urlScene == "orbit") ? "orbit" : "meridian";
    bootSceneId_ = sceneId_;

    // Initial settings: URL wins, then saved preferences, then sensible defaults.
    const std::optional<std::string> urlPreset = paramGet(params_, "preset");
    const std::optional<std::string> urlQuality = paramGet(params_, "quality");
    const std::optional<std::string> urlAuto = paramGet(params_, "auto");
    const std::optional<std::string> savedQuality = storeGet("quality");
    qualityName_ = (urlQuality && qualityPreset(*urlQuality)) ? *urlQuality
        : (savedQuality && qualityPreset(*savedQuality)) ? *savedQuality
        : std::string("high");
    if (urlAuto) {
        autoCamera_ = *urlAuto != "0";
    } else {
        const std::optional<std::string> savedAuto = storeGet("auto");
        autoCamera_ = !(savedAuto && *savedAuto == "0");
    }
    if (reduceMotion_ && !urlAuto) autoCamera_ = false;
    const std::optional<std::string> pausedParam = paramGet(params_, "paused");
    paused_ = pausedParam.has_value() && *pausedParam == "1";

    // Apply URL/UI state early where possible.
    const std::optional<std::string> hudParam = paramGet(params_, "hud");
    hudHidden_ = hudParam.has_value() && *hudParam == "0";
    setAutoCamera(autoCamera_, true);

    // Initial camera choice. The preset is applied once the scene exists (see
    // finalizeBootStep), because camera presets are owned by the scene class.
    bootPresetId_ = urlPreset ? *urlPreset
        : (bootSceneId_ == "orbit" ? std::string("orbit") : std::string("hero"));
    refreshSceneUi();

    setLoader("Awakening the renderer", 7);
    // Both scenes build their globe from the page's preloaded Earth canvases:
    // orbit immediately, and Meridian for the high-altitude hand-off. Wait for
    // the same shared maps before either scene's textures are created.
    setLoader("Fetching Earth imagery", 12);
    earthAssetTicks_ = 0;
    awaitEarthAssetsThenBoot();
}

bool App::earthAssetsReady() {
    return EM_ASM_INT({
        try {
            return (window.__earthAssets && window.__earthAssets.ready) ? 1 : 0;
        } catch (_) {
            return 1;
        }
    }) != 0;
}

void App::awaitEarthAssetsThenBoot() {
    earthAssetTimer_ = 0;
    if (earthAssetsReady() || earthAssetTicks_ >= 200) {
        nextFrame([this]() { this->bootCheckGpuAndInit(); });
        return;
    }
    earthAssetTicks_++;
    earthAssetTimer_ = emscripten_set_timeout(assetPollCb, 40, this);
}

void App::bootCheckGpuAndInit() {
    const bool hasGpu = EM_ASM_INT({
        try {
            return (typeof navigator !== 'undefined' && navigator.gpu) ? 1 : 0;
        } catch (_) {
            return 0;
        }
    }) != 0;
    if (!hasGpu) {
        showError("WebGPU is not available in this browser. Use a current Chrome, Edge, Safari or Firefox with hardware acceleration enabled and WebGPU turned on. This page must be served from http://localhost (not opened from disk).");
        return;
    }

    EngineCallbacks callbacks;
    callbacks.onStage = [this](const char* stage) {
        if (!stage) return;
        const std::string s(stage);
        if (s == "compiling shaders") setLoader("Compiling WGSL shaders", 28);
        else if (s == "building pipelines") setLoader("Forging render pipelines", 44);
    };
    callbacks.onDeviceLost = [this](const std::string& message) {
        showError("The GPU device was lost. " + message + " Reload the page to rebuild the renderer.");
    };
    callbacks.onFrame = [this](float dt, Engine&) { this->onEngineFrame(dt); };
    callbacks.onBeforeRender = [this](float dt, Engine&) { this->onEnginePreRender(dt); };

    engine_ = std::make_unique<Engine>("#stage", qualityName_, std::move(callbacks));
    engine_->setRenderingEnabled(windowFocused_ && pageVisible_);
    engine_->init([this]() { this->onEngineReady(); },
                  [this](const std::string& message) { this->showError(message); });
}

void App::onEngineReady() {
    setLoader(bootSceneId_ == "orbit" ? "Opening the orbital window" : "Surveying the Meridian coast", 58);
    nextFrame([this]() { this->buildSceneStep(); });
}

void App::buildSceneStep() {
    if (bootSceneId_ == "orbit") {
        if (!ensureOrbit()) {
            showError("Could not build the Rocket Pod in Orbit scene.");
            return;
        }
        scene_ = &orbit_->scene();
        setLoader("Rolling out the rocket pod", 72);
        nextFrame([this]() { this->fuelStep(); });
        return;
    }
    if (!ensureMeridian()) {
        showError("Could not build the Meridian Launch Complex scene.");
        return;
    }
    scene_ = &meridian_->scene();
    setLoader("Raising the service tower", 72);
    nextFrame([this]() { this->fuelStep(); });
}

void App::fuelStep() {
    setLoader(bootSceneId_ == "orbit" ? "Plotting the low-orbit track" : "Fuelling Long Ascent 07", 82);
    nextFrame([this]() { this->setSceneStep(); });
}

void App::setSceneStep() {
    engine_->setScene(scene_);
    setLoader(bootSceneId_ == "orbit" ? "Lighting the planet limb" : "Baking sunset light and reflections", 92);
    nextFrame([this]() { this->finalizeBootStep(); });
}

void App::finalizeBootStep() {
    if (qualityName_ != "high") engine_->setQuality(qualityName_);
    const CameraPreset* bootPreset = presetById(bootPresetId_);
    applyPresetToInterface(bootPreset, false);
    currentPreset_ = bootPreset;
    rig_ = rigFromPreset(*bootPreset, orbitViewYOffset());
    hasRig_ = true;
    transition_.reset();
    driftTime_ = 0.0;
    driftWeight_ = autoCamera_ ? 1.0f : 0.0f;
    user_ = UserInput{};
    refreshSceneUi();
    applyRig(rig_);
    if (paused_) engine_->setPaused(true);
    engine_->start();
    finishBoot();
}

void App::finishBoot() {
    bootProgress_ = 1.0f;
    bootStatus_ = "Ready";
    ready_ = true;
    syncHookFacade();
    if (hookCreated_) {
        hook_.set("version", std::string("0.1.0"));
        hook_.set("scene", hookScene_);
        hook_.set("engine", hookEngine_);
        if (!hookScene_.isUndefined() && scene_) hookScene_.set("time", static_cast<double>(scene_->time));
        hook_.set("ready", true);
    }
    hud_.invalidate();
}

// ---------------------------------------------------------------------------
// window.__pookoo hook
// ---------------------------------------------------------------------------

void App::installHelpers() {
    EM_ASM({
        try {
            window.__pookooStoreGet = function (key) {
                try { return localStorage.getItem('pookoo.' + key); } catch (_) { return null; }
            };
            window.__pookooStoreSet = function (key, value) {
                try { localStorage.setItem('pookoo.' + key, String(value)); } catch (_) {}
            };
        } catch (_) {}
    });
}

val App::cameraVal() {
    val out = val::object();
    out.set("scene", sceneId_);
    out.set("preset", currentPreset_ ? currentPreset_->id : std::string("hero"));
    Vec3 position{0, 0, 0};
    Vec3 target{0, 0, 0};
    float fovY = currentPreset_ ? currentPreset_->fovY : 42.0f;
    if (scene_) {
        position = scene_->camera.position;
        target = scene_->camera.target;
        fovY = scene_->camera.fovY;
    } else if (currentPreset_) {
        position = currentPreset_->position;
        target = currentPreset_->target;
    }
    out.set("position", vecVal(position));
    out.set("target", vecVal(target));
    out.set("fovY", fovY);
    return out;
}

val App::infoVal() {
    val out = val::object();
    out.set("version", std::string("0.1.0"));
    out.set("scene", sceneId_);
    std::string quality = qualityName_;
    int outW = 2, outH = 2, renW = 2, renH = 2;
    double dpr = 1.0;
    double fps = 0.0;
    int shadowMap = 0, envBakes = 0, draws = 0;
    double triangles = 0.0;
    if (engine_) {
        quality = engine_->qualityName();
        const Engine::Size& size = engine_->size();
        outW = size.outputWidth;
        outH = size.outputHeight;
        renW = size.renderWidth;
        renH = size.renderHeight;
        dpr = size.dpr;
        fps = engine_->telemetry().fps;
        if (Renderer* r = engine_->renderer()) {
            shadowMap = static_cast<int>(r->shadowSize());
            envBakes = r->stats().envBakes;
            draws = r->stats().draws;
            triangles = r->stats().triangles;
        }
    }
    out.set("quality", quality);
    val size = val::object();
    size.set("outputWidth", outW);
    size.set("outputHeight", outH);
    size.set("renderWidth", renW);
    size.set("renderHeight", renH);
    size.set("dpr", dpr);
    out.set("size", size);
    out.set("fps", fps);
    out.set("shadowMap", shadowMap);
    out.set("envBakes", envBakes);
    out.set("draws", draws);
    out.set("triangles", triangles);
    return out;
}

val App::flightStateVal() {
    if (!flight_) return val::null();
    const FlightHudState s = flight_->getHudState();
    const FlightAttitude a = flight_->getAttitudeInfo();

    auto fuelVal = [](const FuelState& f) {
        val o = val::object();
        o.set("attached", f.attached);
        o.set("active", f.active);
        o.set("fraction", f.fraction);
        o.set("prop", f.prop);
        o.set("propMax", f.propMax);
        return o;
    };

    val out = val::object();
    out.set("phase", s.phase);
    out.set("altitude", s.altitude);
    out.set("verticalSpeed", s.verticalSpeed);
    out.set("speed", s.speed);
    out.set("downrange", s.downrange);
    out.set("twr", s.twr);
    out.set("mass", s.mass);
    out.set("throttle", s.throttle);
    out.set("missionTime", s.missionTime);
    out.set("timeWarp", s.timeWarp);
    out.set("sasOn", s.sasOn);
    out.set("sasMode", s.sasMode);
    out.set("sasModeLabel", s.sasModeLabel);
    out.set("rcsOn", s.rcsOn);
    val fuel = val::object();
    fuel.set("boosters", fuelVal(s.fuel.boosters));
    fuel.set("core", fuelVal(s.fuel.core));
    fuel.set("upper", fuelVal(s.fuel.upper));
    out.set("fuel", fuel);
    out.set("gForce", s.gForce);
    out.set("deltaVTotal", s.deltaVTotal);
    val stageDv = val::array();
    for (size_t i = 0; i < s.stageParts.size(); i++) {
        const StageDeltaV& part = s.stageParts[i];
        val o = val::object();
        o.set("deltaV", part.deltaV);
        o.set("propellant", part.propellant);
        o.set("attached", part.attached);
        o.set("active", part.active);
        stageDv.call<void>("push", o);
    }
    out.set("stageDv", stageDv);
    val stage = val::object();
    stage.set("index", s.stage.index);
    stage.set("total", s.stage.total);
    stage.set("number", s.stage.number);
    stage.set("label", s.stage.label);
    stage.set("short", s.stage.shortName);
    stage.set("shortName", s.stage.shortName);
    stage.set("hint", s.stage.hint);
    stage.set("canStage", s.stage.canStage);
    if (s.stage.nextId.empty()) stage.set("nextId", val::null());
    else stage.set("nextId", s.stage.nextId);
    out.set("stage", stage);
    out.set("thrust", s.thrust);
    out.set("engineOn", s.engineOn);
    out.set("apoapsis", s.apoapsis);
    out.set("timeToApoapsis", s.timeToApoapsis);
    out.set("apexEscape", s.apexEscape);
    out.set("apexPast", s.apexPast);
    out.set("launched", s.launched);
    out.set("crashed", s.crashed);
    out.set("spaceReached", s.spaceReached);
    out.set("target", s.target);
    out.set("maxQPeak", s.maxQPeak);

    val attitude = val::object();
    attitude.set("pitchDeg", a.pitchDeg);
    if (a.hasHeading) attitude.set("headingDeg", a.headingDeg);
    else attitude.set("headingDeg", val::null());
    attitude.set("nose", vecVal(a.nose));
    out.set("attitude", attitude);
    return out;
}

void App::createHook() {
    val h = val::object();
    h.set("ready", false);
    h.set("version", std::string("0.1.0"));

    h.set("sceneId", sceneId_);
    h.set("mapView", false);
    h.set("setScene", val::module_property("pookooAppSetScene"));
    h.set("setPreset", val::module_property("pookooAppSetPreset"));
    h.set("setQuality", val::module_property("pookooAppSetQuality"));
    h.set("setAutoCamera", val::module_property("pookooAppSetAutoCamera"));
    h.set("setPaused", val::module_property("pookooAppSetPaused"));
    h.set("setHudHidden", val::module_property("pookooAppSetHudHidden"));
    h.set("setSky", val::module_property("pookooAppSetSky"));
    h.set("startFlight", val::module_property("pookooAppStartFlight"));
    h.set("resetFlight", val::module_property("pookooAppResetFlight"));
    h.set("startOrbit", val::module_property("pookooAppStartOrbit"));
    h.set("stopOrbit", val::module_property("pookooAppStopOrbit"));
    h.set("hudButtons", val::module_property("pookooAppHudButtons"));
    h.set("getFlightState", val::module_property("pookooAppGetFlightState"));
    h.set("getCamera", val::module_property("pookooAppGetCamera"));
    h.set("getInfo", val::module_property("pookooAppGetInfo"));
    h.set("getUiState", val::module_property("pookooAppGetUiState"));

    // Live scene facade. The reference shell exposed the real JS Scene here;
    // the C++ engine keeps the equivalent state behind these mirrored fields.
    val sceneObj = val::object();
    sceneObj.set("time", 0.0);
    val skyObj = val::object();
    skyObj.set("starIntensity", 0.0);
    skyObj.set("skyIntensity", 0.0);
    skyObj.set("cloudCoverage", 0.0);
    skyObj.set("cloudDensity", 0.0);
    skyObj.set("cirrus", 0.0);
    skyObj.set("azimuth", 0.0);
    skyObj.set("elevation", 0.0);
    skyObj.set("sunDiskIntensity", 0.0);
    skyObj.set("sunAngularRadius", 0.0);
    skyObj.set("sunDiskScale", 0.0);
    skyObj.set("exposure", 0.0);
    skyObj.set("bloomIntensity", 0.0);
    skyObj.set("sunDir", val::array());
    sceneObj.set("sky", skyObj);
    val cameraObj = val::object();
    cameraObj.set("far", 45000.0);
    cameraObj.set("near", 0.25);
    sceneObj.set("camera", cameraObj);
    val envRootObj = val::object();
    envRootObj.set("visible", true);
    val planetRootObj = val::object();
    planetRootObj.set("visible", false);
    planetRootObj.set("satelliteMaps", false);
    val planetObj = val::object();
    planetObj.set("root", planetRootObj);
    val userDataObj = val::object();
    userDataObj.set("environmentRoot", envRootObj);
    userDataObj.set("planet", planetObj);
    sceneObj.set("userData", userDataObj);
    h.set("scene", sceneObj);

    val engineObj = val::object();
    engineObj.set("getInfo", val::module_property("pookooAppGetInfo"));
    engineObj.set("setPaused", val::module_property("pookooAppEngineSetPaused"));
    h.set("engine", engineObj);
    h.set("setSceneTime", val::module_property("pookooAppSetSceneTime"));
    createFlightFacade(h);
    createOrbitFacade(h);

    val::global("window").set("__pookoo", h);
    hook_ = h;
    hookScene_ = sceneObj;
    hookEngine_ = engineObj;
    hookSceneSky_ = skyObj;
    hookSceneCamera_ = cameraObj;
    hookSceneEnvRoot_ = envRootObj;
    hookScenePlanetRoot_ = planetRootObj;
    hookCreated_ = true;
    refreshHookPresets();
}

void App::createFlightFacade(val hook) {
    val flt = val::object();
    flt.set("launched", false);
    flt.set("armed", false);
    flt.set("active", false);
    flt.set("crashed", false);
    flt.set("spaceReached", false);
    flt.set("altitude", 0.0);
    flt.set("missionTime", 0.0);
    flt.set("throttle", 1.0);
    flt.set("timeWarp", 1.0);
    flt.set("sasOn", false);
    flt.set("sasMode", 0);
    flt.set("rcsOn", false);
    flt.set("planetView", false);
    flt.set("mapView", false);
    flt.set("stageIndex", 0);
    flt.set("maxQPeak", 0.0);
    flt.set("q", quatVal(Quat{}));
    flt.set("vel", vecVal(Vec3{}));
    flt.set("pos", vecVal(Vec3{}));

    val rootObj = val::object();
    rootObj.set("position", vecVal(Vec3{0.0f, ROCKET_BASE, 0.0f}));
    flt.set("root", rootObj);

    auto makePart = [](float prop) {
        val p = val::object();
        p.set("attached", true);
        p.set("active", false);
        p.set("prop", prop);
        p.set("propMax", prop);
        return p;
    };
    val parts = val::object();
    val boosters = makePart(250000.0f);
    val core = makePart(260000.0f);
    val upper = makePart(85000.0f);
    parts.set("boosters", boosters);
    parts.set("core", core);
    parts.set("upper", upper);
    flt.set("parts", parts);

    val flags = val::object();
    flags.set("liftoff", false);
    flags.set("tower", false);
    flags.set("maxQ", false);
    flags.set("space", false);
    flags.set("crash", false);
    flt.set("flags", flags);

    flt.set("update", val::module_property("pookooAppFlightUpdate"));
    flt.set("stage", val::module_property("pookooAppFlightStage"));
    flt.set("stepTimeWarp", val::module_property("pookooAppFlightStepTimeWarp"));
    hook.set("flight", flt);

    hookFlight_ = flt;
    hookFlightParts_ = parts;
    hookFlightBoosters_ = boosters;
    hookFlightCore_ = core;
    hookFlightUpper_ = upper;
    hookFlightRoot_ = rootObj;
    hookFlightFlags_ = flags;
}

void App::createOrbitFacade(val hook) {
    val orb = val::object();
    orb.set("active", false);
    orb.set("altitude", ORBIT_ALTITUDE);
    orb.set("speed", 0.0);
    orb.set("apoapsis", ORBIT_ALTITUDE);
    orb.set("periapsis", ORBIT_ALTITUDE);
    orb.set("period", 0.0);
    orb.set("bound", true);
    orb.set("engineOn", false);
    orb.set("throttle", 1.0);
    orb.set("propellant", 0.0);
    orb.set("propellantFraction", 0.0);
    orb.set("mass", 0.0);
    orb.set("sasOn", true);
    orb.set("sasMode", 1);
    orb.set("sasModeLabel", std::string("PROGRADE"));
    orb.set("rcsOn", false);
    orb.set("timeWarp", 1.0);
    orb.set("missionTime", 0.0);
    orb.set("engineThrust", 0.0);
    orb.set("q", quatVal(Quat{}));
    orb.set("nose", vecVal(Vec3{0.0f, 1.0f, 0.0f}));
    orb.set("mapView", false);
    hook.set("orbit", orb);
    hookOrbit_ = orb;
}

void App::syncOrbitFacade() {
    if (!hookCreated_ || hookOrbit_.isNull() || hookOrbit_.isUndefined()) return;
    OrbitPodController* controller = orbitController();
    if (!controller) {
        hookOrbit_.set("active", false);
        hookOrbit_.set("altitude", ORBIT_ALTITUDE);
        hookOrbit_.set("speed", 0.0);
        hookOrbit_.set("apoapsis", ORBIT_ALTITUDE);
        hookOrbit_.set("periapsis", ORBIT_ALTITUDE);
        hookOrbit_.set("period", 0.0);
        hookOrbit_.set("bound", true);
        hookOrbit_.set("engineOn", false);
        hookOrbit_.set("throttle", 1.0);
        hookOrbit_.set("propellant", 0.0);
        hookOrbit_.set("propellantFraction", 0.0);
        hookOrbit_.set("mass", 0.0);
        hookOrbit_.set("sasOn", true);
        hookOrbit_.set("sasMode", 1);
        hookOrbit_.set("sasModeLabel", std::string("PROGRADE"));
        hookOrbit_.set("rcsOn", false);
        hookOrbit_.set("timeWarp", 1.0);
        hookOrbit_.set("missionTime", 0.0);
        hookOrbit_.set("engineThrust", 0.0);
        hookOrbit_.set("q", quatVal(Quat{}));
        hookOrbit_.set("nose", vecVal(Vec3{0.0f, 1.0f, 0.0f}));
        hookOrbit_.set("mapView", mapViewActive());
        return;
    }
    hookOrbit_.set("active", orbitControlMode_);
    hookOrbit_.set("altitude", controller->altitude());
    hookOrbit_.set("speed", controller->speed());
    hookOrbit_.set("apoapsis", controller->apoapsisAltitude());
    hookOrbit_.set("periapsis", controller->periapsisAltitude());
    hookOrbit_.set("period", controller->orbitalPeriod());
    hookOrbit_.set("bound", controller->orbitBound());
    hookOrbit_.set("engineOn", controller->engineOn());
    hookOrbit_.set("throttle", controller->throttle());
    hookOrbit_.set("propellant", controller->propellant());
    hookOrbit_.set("propellantFraction", controller->propellantFraction());
    hookOrbit_.set("mass", controller->mass());
    hookOrbit_.set("sasOn", controller->sasOn());
    hookOrbit_.set("sasMode", controller->sasMode());
    hookOrbit_.set("sasModeLabel", std::string(controller->sasModeLabel()));
    hookOrbit_.set("rcsOn", controller->rcsOn());
    hookOrbit_.set("timeWarp", controller->timeWarp());
    hookOrbit_.set("missionTime", controller->missionTime());
    hookOrbit_.set("engineThrust", controller->thrustAcceleration());
    const Quat q = controller->orientation();
    hookOrbit_.set("q", quatVal(q));
    hookOrbit_.set("nose", vecVal(quatRotate(q, Vec3{0.0f, 1.0f, 0.0f})));
    hookOrbit_.set("mapView", mapViewActive());
}

void App::syncHookFacade() {
    if (!hookCreated_) return;
    hook_.set("sceneId", sceneId_);
    hook_.set("mapView", mapViewActive());
    if (scene_) {
        hookScene_.set("time", static_cast<double>(scene_->time));
        hookSceneSky_.set("starIntensity", scene_->sky.starIntensity);
        hookSceneSky_.set("skyIntensity", scene_->sky.skyIntensity);
        hookSceneSky_.set("cloudCoverage", scene_->sky.cloudCoverage);
        hookSceneSky_.set("cloudDensity", scene_->sky.cloudDensity);
        hookSceneSky_.set("cirrus", scene_->sky.cirrus);
        hookSceneSky_.set("azimuth", scene_->sky.azimuth);
        hookSceneSky_.set("elevation", scene_->sky.elevation);
        hookSceneSky_.set("sunDiskIntensity", scene_->sky.sunDiskIntensity);
        hookSceneSky_.set("sunAngularRadius", scene_->sky.sunAngularRadius);
        hookSceneSky_.set("sunDiskScale", scene_->sky.sunDiskScale);
        hookSceneSky_.set("exposure", scene_->post.exposure);
        hookSceneSky_.set("bloomIntensity", scene_->post.bloomIntensity);
        hookSceneSky_.set("sunDir", vecVal(scene_->sky.sunDir()));
        hookSceneCamera_.set("far", scene_->camera.far);
        hookSceneCamera_.set("near", scene_->camera.near);
        if (sceneId_ == "meridian" && meridian_) {
            if (pookoo::Node* environmentRoot = meridian_->environmentRoot()) {
                hookSceneEnvRoot_.set("visible", environmentRoot->visible);
            }
            hookScenePlanetRoot_.set("visible", meridian_->planet().visible);
            hookScenePlanetRoot_.set("satelliteMaps", meridian_->planet().usesSatelliteMaps());
        } else if (sceneId_ == "orbit" && orbit_) {
            hookSceneEnvRoot_.set("visible", false);
            hookScenePlanetRoot_.set("visible", orbit_->planet().visible);
            hookScenePlanetRoot_.set("satelliteMaps", orbit_->planet().usesSatelliteMaps());
        }
    }
    if (flight_) {
        hookFlight_.set("launched", flight_->launched);
        hookFlight_.set("armed", flight_->armed);
        hookFlight_.set("active", flight_->active);
        hookFlight_.set("crashed", flight_->crashed);
        hookFlight_.set("spaceReached", flight_->spaceReached);
        hookFlight_.set("altitude", flight_->altitude);
        hookFlight_.set("missionTime", flight_->missionTime);
        hookFlight_.set("timeWarp", flight_->timeWarp());
        hookFlight_.set("throttle", flight_->throttle);
        hookFlight_.set("sasOn", flight_->sasOn);
        hookFlight_.set("sasMode", flight_->sasMode);
        hookFlight_.set("rcsOn", flight_->rcsOn);
        hookFlight_.set("planetView", flight_->planetViewActive());
        hookFlight_.set("mapView", flightMapMode_ && !orbitActive());
        hookFlight_.set("stageIndex", flight_->currentStageIndex());
        hookFlight_.set("maxQPeak", flight_->peakQ());
        hookFlight_.set("q", quatVal(flight_->q));
        hookFlight_.set("vel", vecVal(flight_->vel));
        hookFlight_.set("pos", vecVal(flight_->pos));
        if (meridian_) {
            Rocket& rocket = meridian_->rocket();
            pookoo::Node* root = rocket.handles().root;
            if (!root) root = &rocket;
            hookFlightRoot_.set("position", vecVal(root->position));
        }
        hookFlightBoosters_.set("attached", flight_->boostersAttached());
        hookFlightBoosters_.set("active", flight_->boostersActive());
        hookFlightCore_.set("attached", flight_->coreAttached());
        hookFlightCore_.set("active", flight_->coreActive());
        hookFlightUpper_.set("attached", flight_->upperAttached());
        hookFlightUpper_.set("active", flight_->upperActive());
        hookFlightFlags_.set("liftoff", flight_->liftoffFlag());
        hookFlightFlags_.set("tower", flight_->towerFlag());
        hookFlightFlags_.set("maxQ", flight_->maxQFlag());
        hookFlightFlags_.set("space", flight_->spaceFlag());
        hookFlightFlags_.set("crash", flight_->crashFlag());
    }
    syncOrbitFacade();
}

void App::debugFlightUpdate(double dt, double time) {
    if (!flight_) return;
    flight_->update(static_cast<float>(dt), static_cast<float>(time));
    syncHookFacade();
}

void App::debugFlightStage() {
    if (!flight_) return;
    flight_->stage();
    syncHookFacade();
}

void App::debugSetSceneTime(double time) {
    if (scene_) scene_->time = static_cast<float>(time);
}

void App::debugEngineSetPaused(bool paused) {
    setPaused(paused, true);
}

// ---------------------------------------------------------------------------
// Event wiring and callbacks
// ---------------------------------------------------------------------------

void App::wireUi() {
    pageVisible_ = EM_ASM_INT({
        try { return document.hidden ? 0 : 1; } catch (e) { return 1; }
    }) != 0;
    emscripten_set_mousedown_callback("#stage", this, true, mouseDownCb);
    emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, false, mouseMoveCb);
    emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, false, mouseUpCb);
    emscripten_set_wheel_callback("#stage", this, false, wheelCb);
    emscripten_set_touchstart_callback("#stage", this, true, touchStartCb);
    emscripten_set_touchmove_callback("#stage", this, true, touchMoveCb);
    emscripten_set_touchend_callback("#stage", this, true, touchEndCb);
    emscripten_set_touchcancel_callback("#stage", this, true, touchCancelCb);
    emscripten_set_dblclick_callback("#stage", this, true, dblClickCb);
    emscripten_set_contextmenu_callback("#stage", this, true, contextMenuCb);
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, true, keyDownCb);
    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, true, keyUpCb);
    emscripten_set_blur_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, false, blurCb);
    emscripten_set_focus_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, false, focusCb);
    emscripten_set_visibilitychange_callback(this, false, visibilityCb);
}

// ---------------------------------------------------------------------------
// Deferred timer callbacks
// ---------------------------------------------------------------------------

void assetPollCb(void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return;
    app->awaitEarthAssetsThenBoot();
}

// ---------------------------------------------------------------------------
// Mouse / wheel / keyboard callbacks
// ---------------------------------------------------------------------------

bool mouseDownCb(int, const EmscriptenMouseEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return false;
    if (event && event->button != 0) return false;
    const float mx = event ? float(event->clientX) : float(app->pointerX_);
    const float my = event ? float(event->clientY) : float(app->pointerY_);
    app->pointerX_ = mx;
    app->pointerY_ = my;
    const HudHit hit = app->hud_.pointerDown(mx, my);
    if (hit.blocked) return true;
    app->cancelTransitionForControl();
    app->dragging_ = true;
    app->dragX_ = mx;
    app->dragY_ = my;
    return true;
}

bool mouseMoveCb(int, const EmscriptenMouseEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app || !event) return false;
    const float mx = float(event->clientX);
    const float my = float(event->clientY);
    app->pointerX_ = mx;
    app->pointerY_ = my;
    app->hud_.pointerMove(mx, my);
    if (!app->dragging_) return false;
    const double dx = static_cast<double>(event->clientX) - app->dragX_;
    const double dy = static_cast<double>(event->clientY) - app->dragY_;
    app->dragX_ = event->clientX;
    app->dragY_ = event->clientY;
    app->user_.yaw -= static_cast<float>(dx) * 0.0031f;
    app->user_.yaw = std::atan2(std::sin(app->user_.yaw), std::cos(app->user_.yaw));
    app->user_.pitch = clampf(app->user_.pitch + static_cast<float>(dy) * 0.0025f, -1.4f, 1.4f);
    return false;
}

bool mouseUpCb(int, const EmscriptenMouseEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app || !event) return false;
    const float mx = float(event->clientX);
    const float my = float(event->clientY);
    app->pointerX_ = mx;
    app->pointerY_ = my;
    const HudHit hit = app->hud_.pointerUp(mx, my);
    if (hit.action != HudAction::None) app->dispatchHud(hit);
    if (!app->dragging_) return hit.blocked;
    app->dragging_ = false;
    return false;
}

bool wheelCb(int, const EmscriptenWheelEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app || !event) return false;
    if (app->hud_.pointerBlocking(float(app->pointerX_), float(app->pointerY_))) return true;
    app->cancelTransitionForControl();
    const double zoom = static_cast<double>(app->user_.zoom) * std::exp(static_cast<double>(event->deltaY) * 0.00082);
    app->user_.zoom = static_cast<float>(std::min(1.85, std::max(0.55, zoom)));
    return true;
}

static const EmscriptenTouchPoint* firstTouch(const EmscriptenTouchEvent* event, bool changedOnly) {
    if (!event) return nullptr;
    for (int i = 0; i < event->numTouches; ++i) {
        if (!changedOnly || event->touches[i].isChanged) return &event->touches[i];
    }
    return event->numTouches > 0 ? &event->touches[0] : nullptr;
}

bool touchStartCb(int, const EmscriptenTouchEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return false;
    const EmscriptenTouchPoint* t = firstTouch(event, true);
    if (!t) return false;
    const float mx = float(t->clientX);
    const float my = float(t->clientY);
    app->pointerX_ = mx;
    app->pointerY_ = my;
    const HudHit hit = app->hud_.pointerDown(mx, my);
    if (hit.blocked) return true;
    app->cancelTransitionForControl();
    app->dragging_ = true;
    app->dragX_ = mx;
    app->dragY_ = my;
    return true;
}

bool touchMoveCb(int, const EmscriptenTouchEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return false;
    const EmscriptenTouchPoint* t = firstTouch(event, true);
    if (!t) return false;
    const float mx = float(t->clientX);
    const float my = float(t->clientY);
    app->pointerX_ = mx;
    app->pointerY_ = my;
    app->hud_.pointerMove(mx, my);
    if (app->dragging_) {
        const double dx = double(t->clientX) - app->dragX_;
        const double dy = double(t->clientY) - app->dragY_;
        app->dragX_ = t->clientX;
        app->dragY_ = t->clientY;
        app->user_.yaw -= static_cast<float>(dx) * 0.0031f;
        app->user_.yaw = std::atan2(std::sin(app->user_.yaw), std::cos(app->user_.yaw));
        app->user_.pitch = clampf(app->user_.pitch + static_cast<float>(dy) * 0.0025f, -1.4f, 1.4f);
    }
    return true;
}

bool touchEndCb(int, const EmscriptenTouchEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return false;
    const EmscriptenTouchPoint* t = firstTouch(event, true);
    if (!t) return false;
    const float mx = float(t->clientX);
    const float my = float(t->clientY);
    app->pointerX_ = mx;
    app->pointerY_ = my;
    const HudHit hit = app->hud_.pointerUp(mx, my);
    if (hit.action != HudAction::None) app->dispatchHud(hit);
    app->dragging_ = false;
    return true;
}

bool touchCancelCb(int, const EmscriptenTouchEvent*, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return false;
    app->dragging_ = false;
    app->hud_.pointerCancel();
    return true;
}

bool dblClickCb(int, const EmscriptenMouseEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app || !event) return false;
    if (app->hud_.pointerBlocking(float(event->clientX), float(event->clientY))) return true;
    app->resetView();
    return false;
}

bool contextMenuCb(int, const EmscriptenMouseEvent*, void*) {
    return true;
}

bool keyDownCb(int, const EmscriptenKeyboardEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app || !event) return false;

    const std::string code(event->code);
    const std::string key(event->key);

    if (app->flightMode_) {
        if (app->resultOpen_) {
            if (code == "Escape") {
                if (!app->resultSuccess_) app->resetFlightMode();
                else app->continueFlight();
                return true;
            }
            return false;
        }
        if (isFlightHeldKey(code)) {
            app->flightKeys_.insert(code);
            app->syncFlightInput();
            app->syncHookFacade();
            return true;
        }
        if (!event->repeat && isFlightDiscreteKey(code)) {
            if (code == "Space") {
                if (app->flight_) app->flight_->stage();
            } else if (code == "KeyT") {
                if (app->flight_) app->flight_->toggleSas();
            } else if (code == "KeyF") {
                if (app->flight_) app->flight_->cycleSasMode();
            } else if (code == "KeyR") {
                if (app->flight_) app->flight_->toggleRcs();
            } else if (code == "KeyZ") {
                if (app->flight_) app->flight_->setThrottle(1.0f);
            } else if (code == "KeyX") {
                if (app->flight_) app->flight_->setThrottle(0.0f);
            } else if (code == "Comma") {
                if (app->flight_) app->flight_->stepTimeWarp(-1);
            } else if (code == "Period") {
                if (app->flight_) app->flight_->stepTimeWarp(1);
            } else if (code == "Backspace") {
                app->resetFlightMode();
            } else if (code == "Escape") {
                app->setPaused(!app->paused_, false);
            } else if (code == "KeyH") {
                app->setHudHidden(!app->hudHidden_);
            } else if (code == "KeyM") {
                app->toggleOrbitMap();
            } else if (code == "Digit6") {
                app->toggleOrbitMap();
            }
        }
        app->syncHookFacade();
        if (isFlightHeldKey(code) || isFlightDiscreteKey(code)) return true;
        return false;
    }

    if (app->orbitControlMode_) {
        if (OrbitPodController* controller = app->orbitController()) {
            if (isOrbitHeldKey(code)) {
                app->orbitKeys_.insert(code);
                app->syncOrbitInput();
                app->syncHookFacade();
                return true;
            }
            if (!event->repeat && isOrbitDiscreteKey(code)) {
                if (code == "Space") controller->toggleEngine();
                else if (code == "KeyT") controller->toggleSas();
                else if (code == "KeyF") controller->cycleSasMode();
                else if (code == "KeyR") controller->toggleRcs();
                else if (code == "KeyZ") controller->setThrottle(1.0f);
                else if (code == "KeyX") controller->setThrottle(0.0f);
                else if (code == "Comma") controller->stepTimeWarp(-1);
                else if (code == "Period") controller->stepTimeWarp(1);
                else if (code == "Backspace") controller->resetOrbit();
                else if (code == "Escape") app->setPaused(!app->paused_, false);
                else if (code == "KeyH") app->setHudHidden(!app->hudHidden_);
                else if (code == "KeyM") app->toggleOrbitMap();
            }
            app->syncHookFacade();
            if (isOrbitHeldKey(code) || isOrbitDiscreteKey(code)) return true;
            return false;
        }
    }

    if (event->ctrlKey || event->metaKey || event->altKey) return false;
    if (code == "Space") {
        app->setPaused(!app->paused_, false);
        return true;
    }
    if (event->repeat) return false;
    std::string k = key;
    for (char& c : k) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (k.size() == 1 && k[0] >= '1' && k[0] <= '9') {
        const std::vector<CameraPreset>& list = app->presets();
        const size_t index = size_t(k[0] - '1');
        if (index < list.size()) {
            app->setPreset(list[index].id, false, false);
            return true;
        }
        if (k[0] == '6' && !app->orbitActive()) {
            app->toggleOrbitMap();
            return true;
        }
        return false;
    }
    if (k == "a") { app->setAutoCamera(!app->autoCamera_, false); return true; }
    if (k == "q") { app->cycleQuality(); return true; }
    if (k == "f") { app->toggleFullscreen(); return true; }
    if (k == "h") { app->setHudHidden(!app->hudHidden_); return true; }
    if (k == "m") { app->toggleOrbitMap(); return true; }
    if (k == "r") { app->resetView(); return true; }
    return false;
}

bool keyUpCb(int, const EmscriptenKeyboardEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app || !event) return false;
    const std::string code(event->code);
    if (app->flightMode_) {
        if (app->flightKeys_.erase(code) > 0) {
            app->syncFlightInput();
            app->syncHookFacade();
            if (isFlightHeldKey(code)) return true;
        }
    }
    if (app->orbitControlMode_) {
        if (app->orbitKeys_.erase(code) > 0) {
            app->syncOrbitInput();
            app->syncHookFacade();
            if (isOrbitHeldKey(code)) return true;
        }
    }
    return false;
}

bool blurCb(int, const EmscriptenFocusEvent*, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return false;
    if (!app->flightKeys_.empty()) {
        app->flightKeys_.clear();
        app->syncFlightInput();
    }
    if (!app->orbitKeys_.empty()) {
        app->orbitKeys_.clear();
        app->syncOrbitInput();
    }
    app->windowFocused_ = false;
    app->updateRenderPolicy();
    return false;
}

bool focusCb(int, const EmscriptenFocusEvent*, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return false;
    app->windowFocused_ = true;
    app->updateRenderPolicy();
    return false;
}

bool visibilityCb(int, const EmscriptenVisibilityChangeEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return false;
    app->pageVisible_ = !(event && event->hidden);
    app->updateRenderPolicy();
    return false;
}


// ---------------------------------------------------------------------------
// Bindings for the window.__pookoo hook
// ---------------------------------------------------------------------------

App* g_app = nullptr;

bool valTruthy(const val& v) {
    if (v.isUndefined() || v.isNull()) return false;
    if (v.isTrue()) return true;
    if (v.isFalse()) return false;
    return val::global("Boolean")(v).as<bool>();
}

std::string valString(const val& v) {
    if (v.isUndefined()) return "undefined";
    if (v.isNull()) return "null";
    if (v.isString()) return v.as<std::string>();
    return val::global("String")(v).as<std::string>();
}

bool hasOwn(const val& obj, const char* key) {
    if (obj.isNull() || obj.isUndefined()) return false;
    return val::global("Object")["prototype"]["hasOwnProperty"].call<bool>("call", obj, val(key));
}

val appHudButtons() {
    val arr = val::array();
    if (!g_app) return arr;
    for (const HudButtonInfo& b : g_app->hud_.buttonInfos()) {
        val o = val::object();
        o.set("action", std::string(hudActionName(b.action)));
        o.set("param", b.param);
        o.set("x", b.x);
        o.set("y", b.y);
        o.set("w", b.w);
        o.set("h", b.h);
        arr.call<void>("push", o);
    }
    return arr;
}

val appGetUiState() {
    if (!g_app) return val::object();
    val o = val::object();
    o.set("scene", g_app->sceneId_);
    o.set("preset", g_app->currentPreset_ ? g_app->currentPreset_->id : std::string(""));
    o.set("paused", g_app->paused_);
    o.set("autoCamera", g_app->autoCamera_);
    o.set("hudHidden", g_app->hudHidden_);
    o.set("flightMode", g_app->flightMode_);
    o.set("orbitControlMode", g_app->orbitControlMode_);
    o.set("orbitMapMode", g_app->mapViewActive());
    o.set("mapView", g_app->mapViewActive());
    o.set("resultOpen", g_app->resultOpen_);
    o.set("resultSuccess", g_app->resultSuccess_);
    o.set("quality", g_app->qualityName_);
    o.set("timeWarp", g_app->flight_ ? g_app->flight_->timeWarp() : 1.0f);
    o.set("rendering", g_app->engine_ ? g_app->engine_->renderingEnabled() : false);
    o.set("windowFocused", g_app->windowFocused_);
    o.set("pageVisible", g_app->pageVisible_);
    o.set("hudTextureWidth", g_app->hud_.textureWidth());
    o.set("hudTextureHeight", g_app->hud_.textureHeight());
    o.set("hudPixelScale", g_app->hudPixelScale_);
    return o;
}

val appGetInfo() { return g_app ? g_app->infoVal() : val::object(); }
val appGetCamera() { return g_app ? g_app->cameraVal() : val::object(); }
val appGetFlightState() { return g_app ? g_app->flightStateVal() : val::null(); }

void appSetPreset(val id, val opts) {
    if (!g_app) return;
    // JS: setPreset(id, { instant: opts?.instant ?? true, silent: true, ...opts })
    bool instant = true;
    bool silent = true;
    if (!opts.isNull() && !opts.isUndefined()) {
        if (hasOwn(opts, "instant")) instant = valTruthy(opts["instant"]);
        if (hasOwn(opts, "silent")) silent = valTruthy(opts["silent"]);
    }
    g_app->setPreset(valString(id), instant, silent);
}

void appSetQuality(val name) {
    if (g_app) g_app->setQuality(valString(name), true);
}
void appSetScene(val id) {
    if (g_app) g_app->switchScene(valString(id), true);
}
void appSetAutoCamera(val on) {
    if (g_app) g_app->setAutoCamera(valTruthy(on), true);
}
void appSetPaused(val value) {
    if (g_app) g_app->setPaused(valTruthy(value), true);
}
void appSetHudHidden(val hidden) {
    if (g_app) g_app->setHudHidden(valTruthy(hidden));
}
// Test/tuning facade: adjust the live sky without rebuilding. Used to probe
// volumetric cloud placement and coverage from the browser console.
void appSetSky(val sky) {
    if (!g_app || !g_app->scene_ || sky.isNull() || sky.isUndefined()) return;
    Sky& s = g_app->scene_->sky;
    auto num = [&](const char* key, float& out) {
        if (hasOwn(sky, key)) out = float(sky[key].as<double>());
    };
    num("cloudCoverage", s.cloudCoverage);
    num("cloudDensity", s.cloudDensity);
    num("cloudAltitude", s.cloudAltitude);
    num("cloudThickness", s.cloudThickness);
    num("cloudSpeed", s.cloudSpeed);
    num("cloudScale", s.cloudScale);
    num("cloudDetail", s.cloudDetail);
    num("cloudBias", s.cloudBias);
    num("cirrus", s.cirrus);
    if (hasOwn(sky, "azimuth") || hasOwn(sky, "elevation")) {
        s.hasSunDirection = false;
        num("azimuth", s.azimuth);
        num("elevation", s.elevation);
    }
    num("sunDiskIntensity", s.sunDiskIntensity);
    num("sunDiskScale", s.sunDiskScale);
    num("sunAngularRadius", s.sunAngularRadius);
    num("starIntensity", s.starIntensity);
    num("skyIntensity", s.skyIntensity);
    if (hasOwn(sky, "exposure")) g_app->scene_->post.exposure = float(sky["exposure"].as<double>());
    if (hasOwn(sky, "bloomIntensity")) {
        g_app->scene_->post.bloomIntensity = float(sky["bloomIntensity"].as<double>());
    }
    if (hasOwn(sky, "cloudOffset")) {
        val o = sky["cloudOffset"];
        s.cloudOffset.x = float(o[0].as<double>());
        s.cloudOffset.y = float(o[1].as<double>());
    }
}
void appStartFlight() {
    if (g_app) g_app->startFlightMode();
}
void appResetFlight() {
    if (g_app) g_app->resetFlightMode();
}
void appStartOrbit() {
    if (g_app) g_app->startOrbitControl();
}
void appStopOrbit() {
    if (g_app) g_app->stopOrbitControl();
}
void appFlightUpdate(val dt, val time) {
    if (g_app) g_app->debugFlightUpdate(dt.as<double>(), time.as<double>());
}
void appFlightStage() {
    if (g_app) g_app->debugFlightStage();
}
void appFlightStepTimeWarp(val direction) {
    if (!g_app || !g_app->flight_) return;
    g_app->flight_->stepTimeWarp(direction.as<int>());
    g_app->syncHookFacade();
}
void appEngineSetPaused(val value) {
    if (g_app) g_app->debugEngineSetPaused(valTruthy(value));
}
void appSetSceneTime(val time) {
    if (g_app) g_app->debugSetSceneTime(time.as<double>());
}

} // namespace

EMSCRIPTEN_BINDINGS(game_app) {
    emscripten::function("pookooAppGetInfo", &appGetInfo);
    emscripten::function("pookooAppGetUiState", &appGetUiState);
    emscripten::function("pookooAppGetCamera", &appGetCamera);
    emscripten::function("pookooAppGetFlightState", &appGetFlightState);
    emscripten::function("pookooAppSetPreset", &appSetPreset);
    emscripten::function("pookooAppSetScene", &appSetScene);
    emscripten::function("pookooAppSetQuality", &appSetQuality);
    emscripten::function("pookooAppSetAutoCamera", &appSetAutoCamera);
    emscripten::function("pookooAppSetPaused", &appSetPaused);
    emscripten::function("pookooAppSetHudHidden", &appSetHudHidden);
    emscripten::function("pookooAppSetSky", &appSetSky);
    emscripten::function("pookooAppStartFlight", &appStartFlight);
    emscripten::function("pookooAppResetFlight", &appResetFlight);
    emscripten::function("pookooAppStartOrbit", &appStartOrbit);
    emscripten::function("pookooAppStopOrbit", &appStopOrbit);
    emscripten::function("pookooAppHudButtons", &appHudButtons);
    emscripten::function("pookooAppFlightUpdate", &appFlightUpdate);
    emscripten::function("pookooAppFlightStage", &appFlightStage);
    emscripten::function("pookooAppFlightStepTimeWarp", &appFlightStepTimeWarp);
    emscripten::function("pookooAppEngineSetPaused", &appEngineSetPaused);
    emscripten::function("pookooAppSetSceneTime", &appSetSceneTime);
}

int main() {
    App* app = new App();
    g_app = app;
    app->installHelpers();
    app->createHook();
    app->wireUi();
    app->bootStart();
    return 0;
}
