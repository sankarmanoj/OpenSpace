// Long Ascent — Meridian Launch Complex: C++ application shell.
//
// C++ port of the original JavaScript shell: engine boot/loader, DOM interface,
// camera rig and transitions, pointer/wheel/keyboard input, telemetry, the
// manual-launch flight HUD/result dialog and the window.__pookoo debug hook.
// No game/application logic lives in JavaScript files; the browser page loads
// only Emscripten's generated loader. Small DOM/storage bridges are EM_ASM
// strings compiled into the wasm module from this C++ file.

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

std::string jsFixed(double value, int digits) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", digits, value);
    return std::string(buf);
}

// JavaScript Math.round: halves round toward +Infinity.
double jsRound(double value) { return std::floor(value + 0.5); }
long jsRoundLong(double value) { return static_cast<long>(jsRound(value)); }

std::string formatAlt(double meters) {
    const double v = std::max(0.0, meters);
    if (v >= 1000.0) return jsFixed(v / 1000.0, v >= 100000.0 ? 1 : 2) + " km";
    return std::to_string(jsRoundLong(v)) + " m";
}

std::string formatSpeed(double value) {
    const double a = std::abs(value);
    if (a >= 1000.0) return jsFixed(value / 1000.0, 2) + " km/s";
    return std::to_string(jsRoundLong(value)) + " m/s";
}

std::string formatDeltaV(double value) {
    return std::to_string(jsRoundLong(std::max(0.0, value))) + " m/s";
}

std::string formatClock(double seconds) {
    const long s = static_cast<long>(std::floor(std::max(0.0, seconds)));
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%02ld:%02ld", s / 60, s % 60);
    return std::string(buf);
}

std::string formatSigned(double value, int digits = 0) {
    const std::string sign = value >= 0.0 ? "+" : "\xE2\x88\x92"; // U+2212 minus
    if (digits > 0) return sign + jsFixed(std::abs(value), digits);
    const long rounded = static_cast<long>(std::llabs(static_cast<long long>(jsRound(value))));
    return sign + std::to_string(rounded);
}

std::string formatHeading(bool hasHeading, double degrees) {
    if (!hasHeading) return "\xE2\x80\x94"; // U+2014 em dash
    const long r = static_cast<long>(std::fmod(jsRound(degrees), 360.0));
    std::string s = std::to_string(r);
    if (s.size() < 3) s = std::string(3 - s.size(), '0') + s;
    return s + "\xC2\xB0"; // degree sign
}

std::string formatCount(double n) {
    if (n >= 1e6) return jsFixed(n / 1e6, n >= 1e7 ? 0 : 1) + "M";
    if (n >= 1e3) return std::to_string(jsRoundLong(n / 1e3)) + "K";
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", n);
    return std::string(buf);
}

// Mirrors drawSpaceProfile() from the reference shell: the ballistic altitude
// chart shown once the vehicle is high enough.
void drawSpaceProfile(Canvas2D& ctx, const FlightHudState& state) {
    const float W = float(ctx.width());
    const float H = float(ctx.height());
    ctx.clearRect(0, 0, W, H);

    CanvasGradient bg = ctx.createLinearGradient(0, 0, 0, H);
    bg.addColorStop(0.0f, "#0a1629");
    bg.addColorStop(0.58f, "#050b16");
    bg.addColorStop(1.0f, "#03060c");
    ctx.setFillStyle(bg);
    ctx.fillRect(0, 0, W, H);

    // Sparse, deterministic stars behind the profile.
    auto frac = [](double x) {
        double r = std::fmod(x, 1.0);
        if (r < 0.0) r += 1.0;
        return r;
    };
    ctx.setFillStyle("rgb(200, 220, 255)");
    for (int i = 0; i < 42; i++) {
        const float sx = float(frac(std::sin(i * 91.7 + 3.1) * 43758.5453) * W);
        const float sy = float(frac(std::sin(i * 17.3 + 9.2) * 24634.6345) * H * 0.72);
        ctx.setGlobalAlpha(0.12f + float((i * 7) % 11) / 45.0f);
        ctx.beginPath();
        ctx.arc(sx, sy, 0.7f + float(i % 3) * 0.35f, 0.0f, TAU);
        ctx.fill();
    }
    ctx.setGlobalAlpha(1.0f);

    const float left = 74.0f;
    const float right = W - 22.0f;
    const float top = 26.0f;
    const float base = H - 58.0f;
    const float plotW = right - left;
    const float plotH = base - top;
    const bool escape = state.apexEscape || !std::isfinite(state.apoapsis);
    float topAlt = std::max({200000.0f, state.target * 1.25f, state.altitude * 1.15f});
    if (escape) topAlt = std::max(topAlt, 600000.0f);
    else topAlt = std::max(topAlt, state.apoapsis * 1.12f);
    topAlt = std::max(200000.0f, std::min(900000.0f, std::ceil(topAlt / 50000.0f) * 50000.0f));
    auto yOf = [&](float alt) {
        return base - clampf(alt / topAlt, 0.0f, 1.0f) * plotH;
    };

    // Planet limb and its 70 km atmosphere band.
    ctx.save();
    ctx.beginPath();
    ctx.rect(left, 0.0f, plotW, H);
    ctx.clip();
    const float pcx = (left + right) / 2.0f;
    const float planetR = 1700.0f;
    const float pcy = base + planetR;
    const float arcHalf = std::asin(clampf((plotW / 2.0f + 16.0f) / planetR, 0.0f, 1.0f));
    const float arcStart = -PI / 2.0f - arcHalf;
    const float arcEnd = -PI / 2.0f + arcHalf;
    const float atmoPx = (70000.0f / topAlt) * plotH;

    ctx.beginPath();
    ctx.arc(pcx, pcy, planetR, arcStart, arcEnd, false);
    ctx.lineTo(right, H);
    ctx.lineTo(left, H);
    ctx.closePath();
    CanvasGradient planetFill = ctx.createLinearGradient(0.0f, base - 20.0f, 0.0f, H);
    planetFill.addColorStop(0.0f, "#1c4b54");
    planetFill.addColorStop(0.35f, "#0d2f3b");
    planetFill.addColorStop(1.0f, "#041018");
    ctx.setFillStyle(planetFill);
    ctx.fill();

    ctx.beginPath();
    ctx.arc(pcx, pcy, planetR, arcStart, arcEnd, false);
    ctx.arc(pcx, pcy, planetR + atmoPx, arcEnd, arcStart, true);
    ctx.closePath();
    CanvasGradient airFill = ctx.createLinearGradient(0.0f, base - atmoPx, 0.0f, base);
    airFill.addColorStop(0.0f, "rgba(80, 140, 255, 0)");
    airFill.addColorStop(0.55f, "rgba(80, 145, 255, 0.20)");
    airFill.addColorStop(1.0f, "rgba(110, 175, 255, 0.42)");
    ctx.setFillStyle(airFill);
    ctx.fill();

    ctx.beginPath();
    ctx.arc(pcx, pcy, planetR, arcStart, arcEnd, false);
    ctx.setStrokeStyle("rgba(150, 220, 255, 0.55)");
    ctx.setLineWidth(2.2f);
    ctx.stroke();
    ctx.restore();

    // Altitude grid.
    ctx.setFont("600 19px \"SF Mono\", ui-monospace, Menlo, monospace");
    ctx.setTextBaseline("middle");
    ctx.setTextAlign("right");
    const float step = topAlt <= 200000.0f ? 50000.0f : (topAlt <= 500000.0f ? 100000.0f : 200000.0f);
    for (float a = step; a <= topAlt; a += step) {
        const float y = yOf(a);
        ctx.setStrokeStyle("rgba(167, 214, 255, 0.10)");
        ctx.setLineWidth(1.2f);
        ctx.beginPath();
        ctx.moveTo(left, y);
        ctx.lineTo(right, y);
        ctx.stroke();
        ctx.setFillStyle("rgba(210, 225, 245, 0.55)");
        ctx.fillText(std::to_string(jsRoundLong(a / 1000.0)), left - 12.0f, y);
    }
    ctx.setFillStyle("rgba(210, 225, 245, 0.42)");
    ctx.fillText("KM", left - 12.0f, top - 14.0f);

    // Vertical ballistic line.
    const float rocketX = left + plotW * 0.55f;
    const float yNow = yOf(state.altitude);
    const float apexAlt = escape ? topAlt : std::min(topAlt, std::max(state.apoapsis, state.altitude));
    const float yApex = yOf(apexAlt);

    ctx.setStrokeStyle("rgba(167, 214, 255, 0.5)");
    ctx.setLineWidth(2.4f);
    ctx.setLineDash({5.0f, 10.0f});
    ctx.beginPath();
    ctx.moveTo(rocketX, base);
    ctx.lineTo(rocketX, yApex);
    ctx.stroke();
    ctx.setLineDash({});

    ctx.setStrokeStyle("rgba(167, 214, 255, 0.36)");
    ctx.setLineWidth(1.6f);
    ctx.setLineDash({4.0f, 9.0f});
    ctx.beginPath();
    ctx.moveTo(rocketX, yApex);
    ctx.lineTo(right, yApex);
    ctx.stroke();
    ctx.setLineDash({});

    // Target line.
    const float yTarget = yOf(state.target);
    ctx.setStrokeStyle("rgba(255, 173, 102, 0.86)");
    ctx.setLineWidth(2.2f);
    ctx.setLineDash({12.0f, 9.0f});
    ctx.beginPath();
    ctx.moveTo(left, yTarget);
    ctx.lineTo(right, yTarget);
    ctx.stroke();
    ctx.setLineDash({});
    ctx.setFillStyle("rgba(255, 197, 145, 0.94)");
    ctx.setTextAlign("right");
    ctx.fillText("100 KM", right - 6.0f, yTarget - 16.0f);

    // Current altitude tick.
    ctx.setStrokeStyle("rgba(244, 239, 230, 0.22)");
    ctx.setLineWidth(1.2f);
    ctx.beginPath();
    ctx.moveTo(left, yNow);
    ctx.lineTo(rocketX - 12.0f, yNow);
    ctx.stroke();

    // Apex marker.
    ctx.setFillStyle("#a7d6ff");
    ctx.beginPath();
    ctx.moveTo(rocketX, yApex - 12.0f);
    ctx.lineTo(rocketX + 10.0f, yApex);
    ctx.lineTo(rocketX, yApex + 12.0f);
    ctx.lineTo(rocketX - 10.0f, yApex);
    ctx.closePath();
    ctx.fill();
    ctx.setFillStyle("rgba(198, 229, 255, 0.94)");
    ctx.setTextAlign("left");
    ctx.setFont("700 19px \"SF Mono\", ui-monospace, Menlo, monospace");
    const std::string apexLabel = escape ? std::string("ESCAPE")
        : "APEX " + std::to_string(jsRoundLong(state.apoapsis / 1000.0)) + " KM";
    ctx.fillText(apexLabel, rocketX + 20.0f, yApex < top + 32.0f ? yApex + 28.0f : yApex - 22.0f);

    // Rocket silhouette with throttle glow.
    const float flameLength = state.engineOn ? 14.0f + state.throttle * 18.0f : 0.0f;
    ctx.save();
    ctx.translate(rocketX, yNow);
    if (flameLength > 0.0f) {
        CanvasGradient glow = ctx.createRadialGradient(0.0f, 12.0f, 2.0f, 0.0f, 12.0f, 34.0f);
        glow.addColorStop(0.0f, "rgba(255, 160, 72, 0.55)");
        glow.addColorStop(1.0f, "rgba(255, 120, 45, 0)");
        ctx.setFillStyle(glow);
        ctx.beginPath();
        ctx.arc(0.0f, 12.0f, 34.0f, 0.0f, TAU);
        ctx.fill();
        ctx.setFillStyle("rgba(255, 154, 66, 0.96)");
        ctx.beginPath();
        ctx.moveTo(-5.0f, 13.0f);
        ctx.lineTo(0.0f, 13.0f + flameLength);
        ctx.lineTo(5.0f, 13.0f);
        ctx.closePath();
        ctx.fill();
        ctx.setFillStyle("rgba(255, 232, 175, 0.95)");
        ctx.beginPath();
        ctx.moveTo(-2.5f, 13.0f);
        ctx.lineTo(0.0f, 13.0f + flameLength * 0.58f);
        ctx.lineTo(2.5f, 13.0f);
        ctx.closePath();
        ctx.fill();
    }
    ctx.setFillStyle("#f4efe6");
    ctx.beginPath();
    ctx.moveTo(0.0f, -23.0f);
    ctx.lineTo(6.0f, -8.0f);
    ctx.lineTo(6.0f, 11.0f);
    ctx.lineTo(-6.0f, 11.0f);
    ctx.lineTo(-6.0f, -8.0f);
    ctx.closePath();
    ctx.fill();
    ctx.setFillStyle("#ff8a36");
    ctx.fillRect(-6.0f, -3.0f, 12.0f, 5.0f);
    ctx.setFillStyle("#293036");
    ctx.fillRect(-7.0f, 10.0f, 14.0f, 4.0f);
    ctx.restore();
    ctx.setFillStyle("rgba(244, 239, 230, 0.7)");
    ctx.setTextAlign("left");
    ctx.setFont("600 16px \"SF Mono\", ui-monospace, Menlo, monospace");
    ctx.fillText("AS-07", rocketX - 48.0f, yNow - 22.0f);
}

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

void clearTimer(int& timer) {
    if (timer) {
        emscripten_clear_timeout(timer);
        timer = 0;
    }
}

bool isFlightHeldKey(const std::string& code) {
    return code == "KeyW" || code == "KeyS" || code == "KeyA" || code == "KeyD" ||
           code == "KeyQ" || code == "KeyE" || code == "ShiftLeft" || code == "ShiftRight" ||
           code == "ControlLeft" || code == "ControlRight";
}

bool isFlightDiscreteKey(const std::string& code) {
    return code == "Space" || code == "KeyT" || code == "KeyF" || code == "KeyR" ||
           code == "KeyZ" || code == "KeyX" || code == "Backspace" || code == "Escape" ||
           code == "KeyH";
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

enum ClickAction : int {
    CLICK_CAM_TAB = 0,
    CLICK_SCENE,
    CLICK_AUTO,
    CLICK_QUALITY,
    CLICK_PAUSE,
    CLICK_FULLSCREEN,
    CLICK_HIDE,
    CLICK_RESTORE,
    CLICK_RETRY,
    CLICK_LAUNCH,
    CLICK_STAGE,
    CLICK_ABORT,
    CLICK_CONTINUE,
    CLICK_PAD,
    CLICK_ORBIT_PILOT,
    CLICK_ORBIT_EXIT,
    CLICK_ORBIT_BURN,
    CLICK_ORBIT_MAP,
};

struct ClickBinding {
    App* app = nullptr;
    ClickAction action = CLICK_CAM_TAB;
    std::string preset;
    std::string scene;
};

// Emscripten HTML5 callbacks (defined after App).
bool buttonClickCb(int eventType, const EmscriptenMouseEvent* event, void* userData);
bool mouseDownCb(int eventType, const EmscriptenMouseEvent* event, void* userData);
bool mouseMoveCb(int eventType, const EmscriptenMouseEvent* event, void* userData);
bool mouseUpCb(int eventType, const EmscriptenMouseEvent* event, void* userData);
bool wheelCb(int eventType, const EmscriptenWheelEvent* event, void* userData);
bool dblClickCb(int eventType, const EmscriptenMouseEvent* event, void* userData);
bool contextMenuCb(int eventType, const EmscriptenMouseEvent* event, void* userData);
bool keyDownCb(int eventType, const EmscriptenKeyboardEvent* event, void* userData);
bool keyUpCb(int eventType, const EmscriptenKeyboardEvent* event, void* userData);
bool blurCb(int eventType, const EmscriptenFocusEvent* event, void* userData);
bool fullscreenChangeCb(int eventType, const EmscriptenFullscreenChangeEvent* event, void* userData);

void toastTimerCb(void* userData);
void cardTimerCb(void* userData);
void flightEventTimerCb(void* userData);
void orbitEventTimerCb(void* userData);
void loaderHideTimerCb(void* userData);
void bootTimerCb(void* userData);
void assetPollCb(void* userData);

struct App {
    // DOM.
    val doc_;
    val body_;
    std::unordered_map<std::string, val> dom_;

    // Engine and game.
    std::unique_ptr<Engine> engine_;
    std::unique_ptr<MeridianScene> meridian_;
    std::unique_ptr<OrbitScene> orbit_;
    Scene* scene_ = nullptr;
    RocketFlight* flight_ = nullptr;
    std::string sceneId_ = "meridian";
    std::unique_ptr<Canvas2D> navball_;
    std::unique_ptr<Canvas2D> spaceProfile_;
    std::unique_ptr<Canvas2D> orbitNavball_;
    val flightStageColumn_;

    bool ready_ = false;
    bool paused_ = false;
    bool autoCamera_ = true;
    bool flightMode_ = false;
    bool orbitControlMode_ = false;
    bool orbitMapMode_ = false;
    bool resultOpen_ = false;
    bool spaceMode_ = false;
    bool reduceMotion_ = false;
    bool debugLog_ = false;
    std::string qualityName_ = "high";

    // Camera.
    const CameraPreset* currentPreset_ = nullptr;
    bool hasRig_ = false;
    Rig rig_;
    Rig orbitMapReturnRig_;
    std::optional<Transition> transition_;
    double driftTime_ = 0.0;
    float driftWeight_ = 0.0f;
    UserInput user_;
    UserInput orbitMapReturnUser_;
    bool dragging_ = false;
    double dragX_ = 0.0;
    double dragY_ = 0.0;
    double lastUiMs_ = 0.0;

    // Timers / deferred work.
    int toastTimer_ = 0;
    int cardTimer_ = 0;
    int flightEventTimer_ = 0;
    int loaderHideTimer_ = 0;
    int bootTimer_ = 0;
    const CameraPreset* pendingCardPreset_ = nullptr;
    std::function<void()> pendingFrame_;

    // Flight input/UI throttles.
    std::unordered_set<std::string> flightKeys_;
    double lastFlightUiMs_ = 0.0;
    double lastNavballMs_ = 0.0;
    std::unordered_set<std::string> orbitKeys_;
    double lastOrbitUiMs_ = 0.0;
    double lastOrbitNavballMs_ = 0.0;
    int orbitEventTimer_ = 0;
    float orbitTargetOffsetY_ = 0.15f;

    // Boot.
    double bootStartMs_ = 0.0;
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

    std::vector<std::unique_ptr<ClickBinding>> clickBindings_;

    App();

    val el(const char* id);
    void setText(const char* id, const std::string& text);
    bool bodyHas(const char* cls);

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
    void updateTelemetry(bool force);

    // Camera rig.
    void applyRig(const Rig& r);
    Rig displayRig();
    void cancelTransitionForControl();
    void resetView();
    void toggleFullscreen();

    // Flight mode.
    void updateFlightUi(double now, bool force);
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
    void setFuelBar(const char* id, const FuelState& fuel);

    // Orbit control mode.
    void startOrbitControl();
    void stopOrbitControl();
    void toggleOrbitMap();
    void updateOrbitMapUi();
    void syncOrbitInput();
    void clearOrbitKeys();
    void bindOrbitController();
    void updateOrbitUi(double now, bool force);
    void showOrbitEvent(const std::string& title, const std::string& detail, const std::string& type);
    void handleOrbitEvent(const OrbitEvent& ev);
    float orbitViewYOffset() const;
    void syncOrbitFacade();

    // Frame/boot.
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
    void postStartFrames();
    void scheduleFinishBoot();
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

    bool activeElementIsTextInput();
    bool activeElementClosest(const char* selector);
};

// ---------------------------------------------------------------------------
// Small DOM helpers
// ---------------------------------------------------------------------------

App::App() {
    doc_ = val::global("document");
    body_ = doc_["body"];
    navball_ = std::make_unique<Canvas2D>(el("navball"));
    val profileEl = el("spaceProfile");
    if (!profileEl.isNull() && !profileEl.isUndefined()) {
        spaceProfile_ = std::make_unique<Canvas2D>(profileEl);
    }
    val orbitNav = el("orbitNavball");
    if (!orbitNav.isNull() && !orbitNav.isUndefined()) {
        orbitNavball_ = std::make_unique<Canvas2D>(orbitNav);
    }
    flightStageColumn_ = doc_.call<val>("querySelector", std::string(".flight-stage"));
}

val App::el(const char* id) {
    auto it = dom_.find(id);
    if (it != dom_.end()) return it->second;
    val e = doc_.call<val>("getElementById", std::string(id));
    dom_.emplace(std::string(id), e);
    return e;
}

void App::setText(const char* id, const std::string& text) {
    el(id).set("textContent", text);
}

bool App::bodyHas(const char* cls) {
    return body_["classList"].call<bool>("contains", std::string(cls));
}

// ---------------------------------------------------------------------------
// Interface state
// ---------------------------------------------------------------------------

void App::setLoader(const std::string& text, int pct) {
    el("loaderStatus").set("textContent", text);
    el("loaderBarFill")["style"].set("width", std::to_string(pct) + "%");
}

void App::toast(const std::string& message) {
    val t = el("toast");
    if (t.isNull() || t.isUndefined()) return;
    t.set("textContent", message);
    t["classList"].call<void>("add", std::string("show"));
    clearTimer(toastTimer_);
    toastTimer_ = emscripten_set_timeout(toastTimerCb, 1900, this);
}

const std::vector<CameraPreset>& App::presets() const {
    if (sceneId_ == "orbit") {
        if (orbit_) return orbit_->cameraPresets();
    } else if (meridian_) {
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
    body_["classList"].call<void>("toggle", std::string("scene-orbit"), orbit);
    val options = el("sceneSwitch").call<val>("querySelectorAll", std::string(".scene-option"));
    const int n = options["length"].as<int>();
    for (int i = 0; i < n; i++) {
        val opt = options[i];
        const std::string id = opt["dataset"]["scene"].as<std::string>();
        const bool on = id == sceneId_;
        opt["classList"].call<void>("toggle", std::string("is-on"), on);
        opt.call<void>("setAttribute", std::string("aria-pressed"), on ? std::string("true") : std::string("false"));
    }
    el("brandSub").set("textContent", orbit ? std::string("Rocket Pod \xC2\xB7 Earth Orbit")
                                            : std::string("Meridian Launch Complex"));
    doc_.set("title", orbit ? std::string("Long Ascent \xE2\x80\x94 Rocket Pod in Orbit")
                            : std::string("Long Ascent \xE2\x80\x94 Meridian Launch Complex"));
    el("stage").call<void>("setAttribute", std::string("aria-label"), orbit
        ? std::string("Rocket Pod in Orbit: a crewed rocket pod above Earth, rendered in real time by the Pookoo engine.")
        : std::string("Meridian Launch Complex: the Long Ascent 07 rocket on Pad 01 in morning light, rendered in real time by the Pookoo engine."));
    refreshHookPresets();
}

void App::paintSceneCard(const CameraPreset* preset) {
    if (!preset) return;
    el("sceneKicker").set("textContent", preset->kicker);
    el("sceneTitle").set("textContent", preset->title);
    el("sceneSub").set("textContent", preset->subtitle);
    val badge = el("sceneBadge");
    badge.call<void>("replaceChildren");
    val dot = doc_.call<val>("createElement", std::string("span"));
    val text = doc_.call<val>("createTextNode", preset->badge);
    badge.call<void>("append", dot, text);
}

void App::applyPresetToInterface(const CameraPreset* preset, bool animate) {
    if (!preset) return;
    currentPreset_ = preset;
    const bool orbit = orbitActive();
    if (orbit && orbit_) orbit_->setMapView(preset->id == "map");
    val tabs = el(orbit ? "orbitTabs" : "cameraTabs")
        .call<val>("querySelectorAll", orbit ? std::string(".orbit-tab") : std::string(".cam-tab"));
    const int count = tabs["length"].as<int>();
    for (int i = 0; i < count; i++) {
        val tab = tabs[i];
        const std::string pid = tab["dataset"]["preset"].as<std::string>();
        const bool on = pid == preset->id;
        tab["classList"].call<void>("toggle", std::string("active"), on);
        tab.call<void>("setAttribute", std::string("aria-pressed"), on ? std::string("true") : std::string("false"));
    }
    clearTimer(cardTimer_);
    if (!animate) {
        el("sceneCard")["classList"].call<void>("remove", std::string("swap"));
        paintSceneCard(preset);
        return;
    }
    el("sceneCard")["classList"].call<void>("add", std::string("swap"));
    pendingCardPreset_ = preset;
    cardTimer_ = emscripten_set_timeout(cardTimerCb, 150, this);
}

void App::announceSceneSelection(const CameraPreset* preset) {
    // No toast for camera changes; the scene card carries the narrative.
    if (debugLog_ && preset) {
        val::global("console").call<void>("log", std::string("[Long Ascent] camera \xE2\x86\x92"), preset->id);
    }
}

void App::setPreset(const std::string& id, bool instant, bool silent) {
    if (orbitControlMode_) return;
    const CameraPreset* preset = presetById(id);
    if (!preset) return;
    applyPresetToInterface(preset, !instant);
    if (!silent) announceSceneSelection(preset);
    user_.yaw = 0.0f;
    user_.pitch = 0.0f;
    user_.zoom = 1.0f;
    dragging_ = false;
    body_["classList"].call<void>("remove", std::string("dragging"));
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
    body_["classList"].call<void>("remove", std::string("dragging"));
    applyPresetToInterface(preset, false);
    refreshSceneUi();
    applyRig(displayRig());
    updateTelemetry(true);
    syncHookFacade();
    if (!silent) toast(next == "orbit" ? "Entering orbit" : "Returning to Meridian");
}

void App::setAutoCamera(bool on, bool silent) {
    autoCamera_ = on;
    val btn = el("autoBtn");
    btn["classList"].call<void>("toggle", std::string("is-on"), autoCamera_);
    btn.call<void>("setAttribute", std::string("aria-pressed"), autoCamera_ ? std::string("true") : std::string("false"));
    el("autoValue").set("textContent", autoCamera_ ? std::string("On") : std::string("Off"));
    storeSet("auto", autoCamera_ ? "1" : "0");
    if (autoCamera_) driftTime_ = 0.0;
    if (!silent) toast(autoCamera_ ? "Camera drift on" : "Camera drift off");
}

void App::setQuality(const std::string& name, bool silent) {
    if (!qualityPreset(name) || !engine_) return;
    qualityName_ = name;
    const std::string label = qualityLabel(name);
    el("qualityValue").set("textContent", label);
    engine_->setQuality(name);
    storeSet("quality", name);
    int shadow = 0;
    if (Renderer* r = engine_->renderer()) shadow = static_cast<int>(r->shadowSize());
    el("telShadow").set("textContent", shadowLabel(shadow));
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
    body_["classList"].call<void>("toggle", std::string("is-paused"), paused_);
    el("statusText").set("textContent", paused_
        ? std::string("Held")
        : (flightMode_ ? std::string("Flight") : (orbitControlMode_ ? std::string("Piloting") : std::string("Live"))));
    val pauseBtn = el("pauseBtn");
    if (flightMode_) {
        pauseBtn.call<void>("setAttribute", std::string("aria-label"), paused_ ? std::string("Resume flight") : std::string("Hold flight"));
        pauseBtn.set("title", paused_ ? std::string("Resume flight (Esc)") : std::string("Hold flight (Esc)"));
    } else if (orbitControlMode_) {
        pauseBtn.call<void>("setAttribute", std::string("aria-label"), paused_ ? std::string("Resume pod") : std::string("Hold pod"));
        pauseBtn.set("title", paused_ ? std::string("Resume pod (Esc)") : std::string("Hold pod (Esc)"));
    } else {
        pauseBtn.call<void>("setAttribute", std::string("aria-label"), paused_ ? std::string("Resume scene time") : std::string("Hold the scene"));
        pauseBtn.set("title", paused_ ? std::string("Resume scene time (Space)") : std::string("Hold scene time (Space)"));
    }
    if (!silent) toast(paused_ ? "Scene time held" : "Scene time resumed");
}

void App::setHudHidden(bool hidden) {
    body_["classList"].call<void>("toggle", std::string("hud-hidden"), hidden);
    if (!hidden) el("restoreHud").call<void>("blur");
}

void App::updateTelemetry(bool force) {
    if (!engine_) return;
    const double now = emscripten_get_now();
    if (!force && now - lastUiMs_ < 180.0) return;
    lastUiMs_ = now;
    const float fps = engine_->telemetry().fps;
    el("telFps").set("textContent", fps > 0.0f ? std::to_string(jsRoundLong(fps)) + " fps" : std::string("\xE2\x80\x94 fps"));
    const Engine::Size& size = engine_->size();
    el("telResolution").set("textContent", std::to_string(size.outputWidth) + "\xC3\x97" + std::to_string(size.outputHeight));
    Renderer* r = engine_->renderer();
    el("telTriangles").set("textContent", formatCount(r ? static_cast<double>(r->stats().triangles) : 0.0) + " tris");
    el("telShadow").set("textContent", shadowLabel(r ? static_cast<int>(r->shadowSize()) : 0));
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
    if (pos.y < 1.25f) pos.y = 1.25f;
    scene_->camera.setPose(pos, r.target, r.fovY);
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
    val event = el("flightEvent");
    if (event.isNull() || event.isUndefined()) return;
    el("flightEventTitle").set("textContent", title);
    el("flightEventDetail").set("textContent", detail);
    event["dataset"].set("type", type);
    event["classList"].call<void>("add", std::string("show"));
    clearTimer(flightEventTimer_);
    flightEventTimer_ = emscripten_set_timeout(flightEventTimerCb, 3000, this);
}

void App::hideFlightResult() {
    resultOpen_ = false;
    el("flightResult")["classList"].call<void>("add", std::string("hidden"));
    body_["classList"].call<void>("remove", std::string("flight-result-open"));
}

void App::showFlightResult(const std::string& kind, const std::string& detail) {
    if (!flight_) return;
    resultOpen_ = true;
    body_["classList"].call<void>("add", std::string("flight-result-open"));
    if (bodyHas("hud-hidden")) setHudHidden(false);
    el("flightResult")["classList"].call<void>("remove", std::string("hidden"));
    const FlightSummary summary = flight_->getSummary();
    const bool success = kind == "success";
    el("flightResultKicker").set("textContent", success ? std::string("FLIGHT COMPLETE") : std::string("FLIGHT FAILURE"));
    el("flightResultTitle").set("textContent", success ? std::string("Space reached") : std::string("Vehicle lost"));
    el("flightResultText").set("textContent",
        success ? std::string("Long Ascent 07 crossed 100 km above Meridian Launch Complex. The flight is held for review.")
                : (detail.empty() ? std::string("Long Ascent 07 did not complete the ascent.") : detail));
    el("resultTime").set("textContent", formatClock(summary.missionTime));
    el("resultAlt").set("textContent", formatAlt(summary.maxAltitude));
    el("resultSpeed").set("textContent", formatSpeed(summary.maxSpeed));
    el("resultQ").set("textContent", jsFixed(summary.maxQ / 1000.0, 1) + " kPa");
    el("continueFlightBtn").set("hidden", !success);
    if (!paused_) {
        setPaused(true, true);
    } else {
        el("statusText").set("textContent", "Held");
        val pauseBtn = el("pauseBtn");
        pauseBtn.call<void>("setAttribute", std::string("aria-label"), std::string("Resume flight"));
        pauseBtn.set("title", std::string("Resume flight (Esc)"));
    }
    updateFlightUi(emscripten_get_now(), true);
}

void App::continueFlight() {
    el("continueFlightBtn").call<void>("blur");
    el("resultPadBtn").call<void>("blur");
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

void App::setFuelBar(const char* id, const FuelState& fuel) {
    val bar = el(id);
    const float pct = (fuel.attached ? fuel.fraction : 0.0f) * 100.0f;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.6g%%", static_cast<double>(pct));
    bar["style"].set("width", std::string(buf));
    bar["classList"].call<void>("toggle", std::string("is-jettisoned"), !fuel.attached);
}

void App::updateFlightUi(double now, bool force) {
    if (!flightMode_ || !flight_) return;
    if (!force && now - lastFlightUiMs_ < 75.0) {
        if (!resultOpen_ && !bodyHas("hud-hidden") && now - lastNavballMs_ > 30.0) {
            drawNavball(*navball_, flight_->getNavballState());
            lastNavballMs_ = now;
        }
        return;
    }
    lastFlightUiMs_ = now;
    const FlightHudState state = flight_->getHudState();
    const FlightAttitude attitude = flight_->getAttitudeInfo();
    const StageState& stage = state.stage;
    const bool space = state.altitude >= 70000.0f || state.spaceReached;
    if (space != spaceMode_) {
        spaceMode_ = space;
        el("flightHud")["classList"].call<void>("toggle", std::string("is-space"), spaceMode_);
        el("flightSpacePanel").call<void>("setAttribute", std::string("aria-hidden"),
            std::string(spaceMode_ ? "false" : "true"));
    }
    if (!flightStageColumn_.isNull() && !flightStageColumn_.isUndefined()) {
        flightStageColumn_["classList"].call<void>("toggle", std::string("is-final"), !stage.canStage);
    }
    el("flightSpeedMode").set("textContent", spaceMode_ ? std::string("Inertial") : std::string("Surface"));

    val phaseEl = el("flightPhase");
    phaseEl.set("textContent", state.phase);
    phaseEl["dataset"].set("phase", state.phase);
    el("flightClock").set("textContent", "T+" + formatClock(state.missionTime));
    el("flightAlt").set("textContent", formatAlt(state.altitude));
    el("flightVspd").set("textContent", formatSigned(state.verticalSpeed) + " m/s");
    el("flightSpeed").set("textContent", formatSpeed(state.speed));
    el("flightRange").set("textContent", formatAlt(state.downrange));
    el("flightTwr").set("textContent", jsFixed(state.twr, 2));
    el("flightMass").set("textContent", std::to_string(jsRoundLong(state.mass)) + " t");

    const float progress = state.target != 0.0f
        ? clampf(state.altitude / state.target, 0.0f, 1.0f)
        : 0.0f;
    el("flightObjectiveFill")["style"].set("width", jsFixed(static_cast<double>(progress) * 100.0, 1) + "%");
    el("flightObjectivePct").set("textContent", std::to_string(jsRoundLong(static_cast<double>(progress) * 100.0)) + "%");

    el("spaceAlt").set("textContent", formatAlt(state.altitude));
    el("spaceVspd").set("textContent", formatSigned(state.verticalSpeed) + " m/s");
    el("spaceApex").set("textContent", state.apexEscape ? std::string("ESCAPE") : formatAlt(state.apoapsis));
    el("spaceApexTime").set("textContent",
        (state.apexEscape || !(state.timeToApoapsis > 0.5f))
            ? std::string("\xE2\x80\x94")
            : formatClock(state.timeToApoapsis));
    el("spaceMass").set("textContent", std::to_string(jsRoundLong(state.mass)) + " t");
    el("spaceObjectiveFill")["style"].set("width", jsFixed(static_cast<double>(progress) * 100.0, 1) + "%");
    el("spaceObjectivePct").set("textContent",
        state.spaceReached ? std::string("100%")
                           : std::to_string(jsRoundLong(static_cast<double>(progress) * 100.0)) + "%");
    el("spaceObjectiveLabel").set("textContent",
        state.spaceReached ? std::string("SPACE LINE CROSSED") : std::string("REACH 100 KM"));

    el("flightThrottleFill")["style"].set("height", jsFixed(static_cast<double>(state.throttle) * 100.0, 1) + "%");
    el("flightThrottleValue").set("textContent", std::to_string(jsRoundLong(static_cast<double>(state.throttle) * 100.0)) + "%");

    el("flightHeading").set("textContent", attitude.hasHeading ? formatHeading(true, attitude.headingDeg) : std::string("\xE2\x80\x94"));
    el("flightPitch").set("textContent", formatSigned(attitude.pitchDeg) + "\xC2\xB0");
    el("flightG").set("textContent", jsFixed(state.gForce, 1));
    el("flightGFill")["style"].set("height",
        jsFixed(clampf(state.gForce / 6.0f, 0.0f, 1.0f) * 100.0f, 1) + "%");
    el("flightDeltaVTotal").set("textContent", formatDeltaV(state.deltaVTotal));
    const char* dvIds[3] = {"stageDvBoosters", "stageDvCore", "stageDvUpper"};
    const char* partIds[3] = {"stagePartBoosters", "stagePartCore", "stagePartUpper"};
    for (int i = 0; i < 3; i++) {
        const StageDeltaV& part = state.stageParts[size_t(i)];
        el(dvIds[i]).set("textContent", formatDeltaV(part.deltaV));
        val row = el(partIds[i]);
        row["classList"].call<void>("toggle", std::string("is-spent"), !part.attached);
        row["classList"].call<void>("toggle", std::string("is-burning"), part.active);
    }

    const bool hasNext = !stage.nextId.empty();
    el("flightStageLabel").set("textContent",
        hasNext ? ("STAGE " + std::to_string(stage.number) + " / " + std::to_string(stage.total)) : std::string("FINAL STAGE"));
    el("flightStageAction").set("textContent", stage.label);
    el("flightStageHint").set("textContent", stage.hint);
    el("stageBtn").set("disabled", !stage.canStage);
    el("stageBtnLabel").set("textContent",
        stage.nextId == "ignition" ? std::string("IGNITE") : (hasNext ? std::string("STAGE") : std::string("DONE")));
    el("stageBtn").call<void>("setAttribute", std::string("aria-label"),
        hasNext ? (stage.label + " (Space)") : std::string("No stages remaining"));

    el("flightSas").set("textContent", state.sasOn ? std::string("ON") : std::string("OFF"));
    el("flightSasMode").set("textContent", state.sasModeLabel);
    el("flightRcs").set("textContent", state.rcsOn ? std::string("ON") : std::string("OFF"));
    el("flightMaxQ").set("textContent", jsFixed(state.maxQPeak / 1000.0, 1) + " kPa");
    el("flightSas")["classList"].call<void>("toggle", std::string("is-on"), state.sasOn);
    el("flightRcs")["classList"].call<void>("toggle", std::string("is-on"), state.rcsOn);
    el("spaceEngine").set("textContent", state.engineOn ? std::string("ON") : std::string("OFF"));
    el("spaceEngine")["classList"].call<void>("toggle", std::string("is-on"), state.engineOn);

    setFuelBar("fuelBoosters", state.fuel.boosters);
    setFuelBar("fuelCore", state.fuel.core);
    setFuelBar("fuelUpper", state.fuel.upper);

    el("statusText").set("textContent", paused_ ? std::string("Held") : std::string("Flight"));
    if (!resultOpen_ && !bodyHas("hud-hidden")) {
        drawNavball(*navball_, flight_->getNavballState());
        lastNavballMs_ = now;
        if (spaceMode_ && spaceProfile_) drawSpaceProfile(*spaceProfile_, state);
    }
}

void App::startFlightMode() {
    if (!ready_ || !engine_ || !scene_ || !flight_ || flightMode_ || orbitActive()) return;
    el("launchBtn").call<void>("blur");
    flightMode_ = true;
    flight_->begin();
    if (paused_) {
        setPaused(false, true);
    } else {
        el("statusText").set("textContent", "Flight");
    }
    flightKeys_.clear();
    syncFlightInput();
    body_["classList"].call<void>("add", std::string("flight-mode"));
    el("flightHud").call<void>("setAttribute", std::string("aria-hidden"), std::string("false"));
    spaceMode_ = false;
    el("flightHud")["classList"].call<void>("remove", std::string("is-space"));
    el("flightSpacePanel").call<void>("setAttribute", std::string("aria-hidden"), std::string("true"));
    if (!flightStageColumn_.isNull() && !flightStageColumn_.isUndefined()) {
        flightStageColumn_["classList"].call<void>("remove", std::string("is-final"));
    }
    clearTimer(flightEventTimer_);
    el("flightEvent")["classList"].call<void>("remove", std::string("show"));
    hideFlightResult();
    el("stageBtn").set("disabled", false);
    val pauseBtn = el("pauseBtn");
    pauseBtn.call<void>("setAttribute", std::string("aria-label"), std::string("Hold flight"));
    pauseBtn.set("title", std::string("Hold flight (Esc)"));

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
    updateFlightUi(emscripten_get_now(), true);
    showFlightEvent("LAUNCH CONTROL", "Press SPACE to ignite stage 1", "info");
    syncHookFacade();
}

void App::resetFlightMode() {
    if (!flightMode_) return;
    if (flight_) flight_->reset();
    flightMode_ = false;
    clearFlightKeys();
    clearTimer(flightEventTimer_);
    el("flightEvent")["classList"].call<void>("remove", std::string("show"));
    hideFlightResult();
    body_["classList"].call<void>("remove", std::string("flight-mode"));
    body_["classList"].call<void>("remove", std::string("flight-result-open"));
    el("flightHud").call<void>("setAttribute", std::string("aria-hidden"), std::string("true"));
    spaceMode_ = false;
    el("flightHud")["classList"].call<void>("remove", std::string("is-space"));
    el("flightSpacePanel").call<void>("setAttribute", std::string("aria-hidden"), std::string("true"));
    if (!flightStageColumn_.isNull() && !flightStageColumn_.isUndefined()) {
        flightStageColumn_["classList"].call<void>("remove", std::string("is-final"));
    }
    if (paused_) setPaused(false, true);
    el("statusText").set("textContent", "Live");
    val pauseBtn = el("pauseBtn");
    pauseBtn.call<void>("setAttribute", std::string("aria-label"), std::string("Hold the scene"));
    pauseBtn.set("title", std::string("Hold / resume scene time (Space)"));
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
    updateTelemetry(true);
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
    el("orbitBtn").call<void>("blur");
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
    clearTimer(orbitEventTimer_);
    el("orbitEvent")["classList"].call<void>("remove", std::string("show"));
    body_["classList"].call<void>("add", std::string("orbit-control-mode"));
    el("orbitHud").call<void>("setAttribute", std::string("aria-hidden"), std::string("false"));
    if (paused_) {
        setPaused(false, true);
    } else {
        el("statusText").set("textContent", "Piloting");
    }
    val pauseBtn = el("pauseBtn");
    pauseBtn.call<void>("setAttribute", std::string("aria-label"), paused_ ? std::string("Resume pod") : std::string("Hold pod"));
    pauseBtn.set("title", paused_ ? std::string("Resume pod (Esc)") : std::string("Hold pod (Esc)"));

    transition_.reset();
    driftTime_ = 0.0;
    driftWeight_ = 0.0f;
    lastOrbitUiMs_ = 0.0;
    lastOrbitNavballMs_ = 0.0;
    applyRig(displayRig());
    updateOrbitUi(emscripten_get_now(), true);
    updateOrbitMapUi();
    showOrbitEvent("ORBITAL CONTROL", "SAS holds prograde \xC2\xB7 SPACE ignites the main engine", "orbit");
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
    clearTimer(orbitEventTimer_);
    el("orbitEvent")["classList"].call<void>("remove", std::string("show"));
    body_["classList"].call<void>("remove", std::string("orbit-control-mode"));
    el("orbitHud").call<void>("setAttribute", std::string("aria-hidden"), std::string("true"));
    if (paused_) setPaused(false, true);
    el("statusText").set("textContent", "Live");
    val pauseBtn = el("pauseBtn");
    pauseBtn.call<void>("setAttribute", std::string("aria-label"), std::string("Hold the scene"));
    pauseBtn.set("title", std::string("Hold / resume scene time (Space)"));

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
    updateTelemetry(true);
    updateOrbitMapUi();
    syncHookFacade();
}

void App::toggleOrbitMap() {
    if (!ready_ || !engine_ || !orbit_ || !orbitActive() || flightMode_) return;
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
            updateOrbitMapUi();
            showOrbitEvent("ORBIT MAP", "Full orbital track \xC2\xB7 M returns to the pod", "orbit");
        } else {
            orbitMapMode_ = false;
            orbit_->setMapView(false);
            rig_ = orbitMapReturnRig_;
            user_ = orbitMapReturnUser_;
            hasRig_ = true;
            applyRig(displayRig());
            orbit_->syncOrbitMap();
            updateOrbitMapUi();
        }
        syncHookFacade();
        return;
    }
    const bool map = currentPreset_ && currentPreset_->id == "map";
    setPreset(map ? "orbit" : "map", false, false);
}

void App::updateOrbitMapUi() {
    val button = el("orbitMapBtn");
    if (button.isNull() || button.isUndefined()) return;
    const bool on = orbitControlMode_ ? orbitMapMode_ : (currentPreset_ && currentPreset_->id == "map");
    button["classList"].call<void>("toggle", std::string("is-on"), on);
    button.call<void>("setAttribute", std::string("aria-pressed"), on ? std::string("true") : std::string("false"));
}

void App::showOrbitEvent(const std::string& title, const std::string& detail, const std::string& type) {
    val event = el("orbitEvent");
    if (event.isNull() || event.isUndefined()) return;
    el("orbitEventTitle").set("textContent", title);
    el("orbitEventDetail").set("textContent", detail);
    event["dataset"].set("type", type);
    event["classList"].call<void>("add", std::string("show"));
    clearTimer(orbitEventTimer_);
    orbitEventTimer_ = emscripten_set_timeout(orbitEventTimerCb, 2800, this);
}

void App::handleOrbitEvent(const OrbitEvent& ev) {
    if (ev.type == "sas" || ev.type == "rcs") return;
    showOrbitEvent(ev.title, ev.detail, ev.type);
}

void App::updateOrbitUi(double now, bool force) {
    if (!orbitControlMode_) return;
    OrbitPodController* controller = orbitController();
    if (!controller) return;
    const bool updateText = force || now - lastOrbitUiMs_ >= 70.0;
    const bool updateBall = force || now - lastOrbitNavballMs_ >= 28.0;
    if (!updateText && !updateBall) return;

    if (updateText) {
        lastOrbitUiMs_ = now;
        const float throttle = controller->throttle();
        const float propFraction = controller->propellantFraction();
        const float warp = controller->timeWarp();
        const float speed = controller->speed();
        const bool bound = controller->orbitBound();
        const bool burning = controller->engineOn() && throttle > 0.002f && controller->propellant() > 0.0f;
        const std::string phase = burning ? std::string("BURN") : (warp > 1.001f ? std::string("WARP") : std::string("COAST"));

        el("orbitClock").set("textContent", "T+" + formatClock(controller->missionTime()));
        val phaseEl = el("orbitPhase");
        phaseEl.set("textContent", phase);
        phaseEl["dataset"].set("phase", phase);
        el("orbitAlt").set("textContent", formatAlt(controller->altitude()));
        el("orbitVelocity").set("textContent", formatSpeed(speed));
        el("orbitSpeed").set("textContent", formatSpeed(speed));
        el("orbitApo").set("textContent", bound ? formatAlt(controller->apoapsisAltitude()) : std::string("ESCAPE"));
        el("orbitPeri").set("textContent", bound ? formatAlt(controller->periapsisAltitude()) : std::string("\xE2\x80\x94"));
        el("orbitPeriod").set("textContent", bound ? formatClock(controller->orbitalPeriod()) : std::string("\xE2\x80\x94"));
        el("orbitMass").set("textContent", jsFixed(static_cast<double>(controller->mass()) / 1000.0, 2) + " t");
        el("orbitPropellant").set("textContent", std::to_string(jsRoundLong(controller->propellant())) + " kg");
        el("orbitPropellantPct").set("textContent", std::to_string(jsRoundLong(propFraction * 100.0f)) + "%");
        el("orbitFuelFill")["style"].set("width", jsFixed(static_cast<double>(propFraction) * 100.0, 1) + "%");
        el("orbitWarp").set("textContent",
            std::string("WARP \xC3\x97") + std::to_string(jsRoundLong(warp)));
        el("orbitThrottleFill")["style"].set("height", jsFixed(static_cast<double>(throttle) * 100.0, 1) + "%");
        el("orbitThrottleValue").set("textContent", std::to_string(jsRoundLong(static_cast<double>(throttle) * 100.0)) + "%");

        const FlightAttitude attitude = controller->attitudeInfo();
        el("orbitHeading").set("textContent", attitude.hasHeading
            ? formatHeading(true, attitude.headingDeg) : std::string("\xE2\x80\x94"));
        el("orbitPitch").set("textContent", formatSigned(attitude.pitchDeg) + "\xC2\xB0");
        el("orbitSas").set("textContent", controller->sasOn() ? std::string("ON") : std::string("OFF"));
        el("orbitRcs").set("textContent", controller->rcsOn() ? std::string("ON") : std::string("OFF"));
        el("orbitSas")["classList"].call<void>("toggle", std::string("is-on"), controller->sasOn());
        el("orbitRcs")["classList"].call<void>("toggle", std::string("is-on"), controller->rcsOn());
        el("orbitSasMode").set("textContent", std::string(controller->sasModeLabel()));

        el("orbitEngineAction").set("textContent",
            burning ? std::string("ENGINE BURN") : (controller->engineOn() ? std::string("ENGINE ARMED") : std::string("ENGINE OFF")));
        el("orbitEngineHint").set("textContent", controller->engineOn()
            ? std::string("SPACE \xC2\xB7 CUT ENGINE") : std::string("SPACE \xC2\xB7 IGNITE"));
        el("orbitBurnLabel").set("textContent", controller->engineOn() ? std::string("CUT") : std::string("IGNITE"));
        el("orbitBurnBtn")["classList"].call<void>("toggle", std::string("is-burning"), burning);
        const float thrust = controller->thrustAcceleration();
        el("orbitThrustG").set("textContent", jsFixed(thrust, 2));
        el("orbitThrustFill")["style"].set("height",
            jsFixed(clampf(thrust / 0.8f, 0.0f, 1.0f) * 100.0f, 1) + "%");
    }

    if (updateBall && orbitNavball_) {
        lastOrbitNavballMs_ = now;
        drawNavball(*orbitNavball_, controller->navballState());
    }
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

void App::onEngineFrame(float dt) {
    if (!ready_ || !scene_) return;
    if (!hookScene_.isUndefined() && !hookScene_.isNull()) {
        hookScene_.set("time", static_cast<double>(scene_->time));
    }
    if (flightMode_ && flight_) {
        // GameScene owns the engine scene.onUpdate callback and runs the
        // flight physics there before rendering. This frame callback runs
        // after the engine renders, so the tracking camera is posed for the
        // next frame (the velocity feed-forward keeps the target current).
        if (!paused_) updateFlightCamera(dt);
        updateFlightUi(emscripten_get_now(), false);
        syncHookFacade();
        return;
    }
    if (orbitControlMode_) {
        if (OrbitPodController* controller = orbitController()) {
            if (!orbitMapMode_) rig_.target.y = controller->altitude() + orbitTargetOffsetY_;
            applyRig(displayRig());
            if (orbitMapMode_ && orbit_) orbit_->syncOrbitMap();
            updateOrbitUi(emscripten_get_now(), false);
            syncHookFacade();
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
    updateTelemetry(false);
    syncHookFacade();
}

// ---------------------------------------------------------------------------
// Errors
// ---------------------------------------------------------------------------

void App::showError(const std::string& message) {
    val::global("console").call<void>("error", std::string("[Long Ascent] fatal:"), message);
    const std::string raw = message.empty() ? std::string("Unknown error") : message;
    // errorMessage.textContent = raw.split('\n').slice(0, 6).join(' ').slice(0, 520);
    std::string joined;
    size_t pos = 0;
    for (int line = 0; line < 6; line++) {
        const size_t nl = raw.find('\n', pos);
        if (line > 0) joined += ' ';
        joined += raw.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        if (nl == std::string::npos) break;
        pos = nl + 1;
        if (pos > raw.size()) break;
    }
    if (joined.size() > 520) joined.resize(520);
    el("errorMessage").set("textContent", joined);
    el("loader")["classList"].call<void>("add", std::string("hidden"));
    body_["classList"].call<void>("add", std::string("error"));
    body_["classList"].call<void>("remove", std::string("ready"));
    el("errorScreen")["classList"].call<void>("remove", std::string("hidden"));
    ready_ = false;
    if (hookCreated_) hook_.set("error", message);
}

// ---------------------------------------------------------------------------
// Input state helpers
// ---------------------------------------------------------------------------

bool App::activeElementIsTextInput() {
    val ae = doc_["activeElement"];
    if (ae.isNull() || ae.isUndefined()) return false;
    val tag = ae["tagName"];
    if (tag.isNull() || tag.isUndefined() || !tag.isString()) return false;
    const std::string t = tag.as<std::string>();
    return t == "INPUT" || t == "TEXTAREA" || t == "SELECT";
}

bool App::activeElementClosest(const char* selector) {
    val ae = doc_["activeElement"];
    if (ae.isNull() || ae.isUndefined()) return false;
    val closest = ae["closest"];
    if (closest.isNull() || closest.isUndefined()) return false;
    val match = ae.call<val>("closest", std::string(selector));
    return !(match.isNull() || match.isUndefined());
}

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
    bootStartMs_ = emscripten_get_now();
    params_ = val::global("URLSearchParams").new_(val::global("window")["location"]["search"]);
    reduceMotion_ = prefersReducedMotion();
    const std::optional<std::string> debugParam = paramGet(params_, "debug");
    debugLog_ = debugParam.has_value() && !debugParam->empty();
    const std::optional<std::string> urlScene = paramGet(params_, "scene");
    sceneId_ = (urlScene && *urlScene == "orbit") ? "orbit" : "meridian";
    bootSceneId_ = sceneId_;
    el("loaderKicker").set("textContent", bootSceneId_ == "orbit"
        ? std::string("Rocket Pod \xC2\xB7 Earth Orbit") : std::string("Meridian Launch Complex"));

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
    el("qualityValue").set("textContent", qualityLabel(qualityName_));

    // Apply URL/UI state early where possible.
    const std::optional<std::string> hudParam = paramGet(params_, "hud");
    if (hudParam.has_value() && *hudParam == "0") body_["classList"].call<void>("add", std::string("hud-hidden"));
    setAutoCamera(autoCamera_, true);
    if (paused_) {
        body_["classList"].call<void>("add", std::string("is-paused"));
        el("statusText").set("textContent", "Held");
    }

    // Initial camera choice. The preset is applied once the scene exists (see
    // finalizeBootStep), because camera presets are owned by the scene class.
    bootPresetId_ = urlPreset ? *urlPreset
        : (bootSceneId_ == "orbit" ? std::string("orbit") : std::string("hero"));
    refreshSceneUi();

    setLoader("Awakening the renderer", 7);
    if (bootSceneId_ == "orbit") {
        // The orbit scene paints the Earth from real satellite maps. Give the
        // page's image preload a moment to finish before building its textures.
        setLoader("Fetching Earth imagery", 12);
        earthAssetTicks_ = 0;
        awaitEarthAssetsThenBoot();
    } else {
        nextFrame([this]() { this->bootCheckGpuAndInit(); });
    }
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

    engine_ = std::make_unique<Engine>("#stage", qualityName_, std::move(callbacks));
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

    setLoader(bootSceneId_ == "orbit" ? "First light over Earth" : "First light over Meridian", 98);
    // Two presented frames make sure the first visible image behind the loader is real.
    postStartFrames();
}

void App::postStartFrames() {
    nextFrame([this]() {
        nextFrame([this]() { this->scheduleFinishBoot(); });
    });
}

void App::scheduleFinishBoot() {
    const double minShow = reduceMotion_ ? 200.0 : 1050.0;
    const double remaining = std::max(0.0, minShow - (emscripten_get_now() - bootStartMs_));
    if (remaining > 0.0) {
        bootTimer_ = emscripten_set_timeout(bootTimerCb, remaining, this);
    } else {
        finishBoot();
    }
}

void App::finishBoot() {
    setLoader("Ready", 100);
    ready_ = true;
    updateTelemetry(true);
    syncHookFacade();
    if (hookCreated_) {
        hook_.set("version", std::string("0.1.0"));
        hook_.set("scene", hookScene_);
        hook_.set("engine", hookEngine_);
        if (!hookScene_.isUndefined() && scene_) hookScene_.set("time", static_cast<double>(scene_->time));
        hook_.set("ready", true);
    }
    body_["classList"].call<void>("add", std::string("ready"));
    // Let the HUD entrance breathe for a beat before hiding the curtain.
    clearTimer(loaderHideTimer_);
    loaderHideTimer_ = emscripten_set_timeout(loaderHideTimerCb, 60, this);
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
    h.set("setScene", val::module_property("pookooAppSetScene"));
    h.set("setPreset", val::module_property("pookooAppSetPreset"));
    h.set("setQuality", val::module_property("pookooAppSetQuality"));
    h.set("setAutoCamera", val::module_property("pookooAppSetAutoCamera"));
    h.set("setPaused", val::module_property("pookooAppSetPaused"));
    h.set("setHudHidden", val::module_property("pookooAppSetHudHidden"));
    h.set("setSky", val::module_property("pookooAppSetSky"));
    h.set("startFlight", val::module_property("pookooAppStartFlight"));
    h.set("resetFlight", val::module_property("pookooAppResetFlight"));
    h.set("getFlightState", val::module_property("pookooAppGetFlightState"));
    h.set("getCamera", val::module_property("pookooAppGetCamera"));
    h.set("getInfo", val::module_property("pookooAppGetInfo"));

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
    sceneObj.set("sky", skyObj);
    val cameraObj = val::object();
    cameraObj.set("far", 45000.0);
    cameraObj.set("near", 0.25);
    sceneObj.set("camera", cameraObj);
    val envRootObj = val::object();
    envRootObj.set("visible", true);
    val planetRootObj = val::object();
    planetRootObj.set("visible", false);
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
    flt.set("sasOn", false);
    flt.set("sasMode", 0);
    flt.set("rcsOn", false);
    flt.set("planetView", false);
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
        hookOrbit_.set("mapView", false);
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
    hookOrbit_.set("mapView", orbitMapMode_ || (currentPreset_ && currentPreset_->id == "map"));
}

void App::syncHookFacade() {
    if (!hookCreated_) return;
    hook_.set("sceneId", sceneId_);
    if (scene_) {
        hookScene_.set("time", static_cast<double>(scene_->time));
        hookSceneSky_.set("starIntensity", scene_->sky.starIntensity);
        hookSceneSky_.set("skyIntensity", scene_->sky.skyIntensity);
        hookSceneSky_.set("cloudCoverage", scene_->sky.cloudCoverage);
        hookSceneSky_.set("cloudDensity", scene_->sky.cloudDensity);
        hookSceneSky_.set("cirrus", scene_->sky.cirrus);
        hookSceneSky_.set("sunDir", vecVal(scene_->sky.sunDir()));
        hookSceneCamera_.set("far", scene_->camera.far);
        hookSceneCamera_.set("near", scene_->camera.near);
        if (sceneId_ == "meridian" && meridian_) {
            if (pookoo::Node* environmentRoot = meridian_->environmentRoot()) {
                hookSceneEnvRoot_.set("visible", environmentRoot->visible);
            }
            hookScenePlanetRoot_.set("visible", meridian_->planet().visible);
        } else if (sceneId_ == "orbit" && orbit_) {
            hookSceneEnvRoot_.set("visible", false);
            hookScenePlanetRoot_.set("visible", orbit_->planet().visible);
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
        hookFlight_.set("throttle", flight_->throttle);
        hookFlight_.set("sasOn", flight_->sasOn);
        hookFlight_.set("sasMode", flight_->sasMode);
        hookFlight_.set("rcsOn", flight_->rcsOn);
        hookFlight_.set("planetView", flight_->planetViewActive());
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
    // Camera tabs are bound from the DOM rather than from the scene preset
    // lists: the scene objects are built lazily and the preset IDs live on the
    // tab elements themselves.
    auto bindPresets = [this](const char* container) {
        val list = el(container);
        if (list.isNull() || list.isUndefined()) return;
        val tabs = list.call<val>("querySelectorAll", std::string("[data-preset]"));
        const int count = tabs["length"].as<int>();
        for (int i = 0; i < count; i++) {
            val tab = tabs[i];
            val dataset = tab["dataset"];
            if (dataset.isNull() || dataset.isUndefined()) continue;
            val preset = dataset["preset"];
            if (preset.isNull() || preset.isUndefined()) continue;
            auto binding = std::make_unique<ClickBinding>();
            binding->app = this;
            binding->action = CLICK_CAM_TAB;
            binding->preset = preset.as<std::string>();
            ClickBinding* raw = binding.get();
            clickBindings_.emplace_back(std::move(binding));
            const std::string sel = std::string("#") + container + " [data-preset=\"" + raw->preset + "\"]";
            emscripten_set_click_callback(sel.c_str(), raw, true, buttonClickCb);
        }
    };
    bindPresets("cameraTabs");
    bindPresets("orbitTabs");

    auto bind = [this](const char* selector, ClickAction action) {
        auto binding = std::make_unique<ClickBinding>();
        binding->app = this;
        binding->action = action;
        ClickBinding* raw = binding.get();
        clickBindings_.emplace_back(std::move(binding));
        emscripten_set_click_callback(selector, raw, true, buttonClickCb);
    };
    auto bindScene = [this](const char* selector, const char* scene) {
        auto binding = std::make_unique<ClickBinding>();
        binding->app = this;
        binding->action = CLICK_SCENE;
        binding->scene = scene;
        ClickBinding* raw = binding.get();
        clickBindings_.emplace_back(std::move(binding));
        emscripten_set_click_callback(selector, raw, true, buttonClickCb);
    };
    bindScene("#sceneSwitch [data-scene=\"meridian\"]", "meridian");
    bindScene("#sceneSwitch [data-scene=\"orbit\"]", "orbit");
    bind("#autoBtn", CLICK_AUTO);
    bind("#qualityBtn", CLICK_QUALITY);
    bind("#pauseBtn", CLICK_PAUSE);
    bind("#fullscreenBtn", CLICK_FULLSCREEN);
    bind("#hideBtn", CLICK_HIDE);
    bind("#restoreHud", CLICK_RESTORE);
    bind("#retryBtn", CLICK_RETRY);
    bind("#launchBtn", CLICK_LAUNCH);
    bind("#stageBtn", CLICK_STAGE);
    bind("#flightAbort", CLICK_ABORT);
    bind("#continueFlightBtn", CLICK_CONTINUE);
    bind("#resultPadBtn", CLICK_PAD);
    bind("#orbitBtn", CLICK_ORBIT_PILOT);
    bind("#orbitExitBtn", CLICK_ORBIT_EXIT);
    bind("#orbitBurnBtn", CLICK_ORBIT_BURN);
    bind("#orbitMapBtn", CLICK_ORBIT_MAP);

    emscripten_set_mousedown_callback("#stage", this, true, mouseDownCb);
    emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, false, mouseMoveCb);
    emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, false, mouseUpCb);
    emscripten_set_wheel_callback("#stage", this, false, wheelCb);
    emscripten_set_dblclick_callback("#stage", this, true, dblClickCb);
    emscripten_set_contextmenu_callback("#stage", this, true, contextMenuCb);
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, true, keyDownCb);
    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, true, keyUpCb);
    emscripten_set_blur_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, false, blurCb);
    emscripten_set_fullscreenchange_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, this, false, fullscreenChangeCb);
}

// ---------------------------------------------------------------------------
// Deferred timer callbacks
// ---------------------------------------------------------------------------

void toastTimerCb(void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return;
    app->toastTimer_ = 0;
    app->el("toast")["classList"].call<void>("remove", std::string("show"));
}

void cardTimerCb(void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return;
    app->cardTimer_ = 0;
    app->paintSceneCard(app->pendingCardPreset_ ? app->pendingCardPreset_ : app->currentPreset_);
    app->el("sceneCard")["classList"].call<void>("remove", std::string("swap"));
}

void flightEventTimerCb(void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return;
    app->flightEventTimer_ = 0;
    app->el("flightEvent")["classList"].call<void>("remove", std::string("show"));
}

void orbitEventTimerCb(void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return;
    app->orbitEventTimer_ = 0;
    app->el("orbitEvent")["classList"].call<void>("remove", std::string("show"));
}

void loaderHideTimerCb(void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return;
    app->loaderHideTimer_ = 0;
    app->el("loader")["classList"].call<void>("add", std::string("hidden"));
}

void bootTimerCb(void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return;
    app->bootTimer_ = 0;
    app->finishBoot();
}

void assetPollCb(void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return;
    app->awaitEarthAssetsThenBoot();
}

// ---------------------------------------------------------------------------
// Mouse / wheel / keyboard callbacks
// ---------------------------------------------------------------------------

bool buttonClickCb(int, const EmscriptenMouseEvent*, void* userData) {
    ClickBinding* binding = static_cast<ClickBinding*>(userData);
    if (!binding || !binding->app) return false;
    App* app = binding->app;
    switch (binding->action) {
        case CLICK_CAM_TAB: {
            app->setPreset(binding->preset, false, false);
            val tab = app->el(app->orbitActive() ? "orbitTabs" : "cameraTabs").call<val>("querySelector",
                std::string("[data-preset=\"") + binding->preset + "\"]");
            if (!tab.isNull() && !tab.isUndefined()) tab.call<void>("blur");
            break;
        }
        case CLICK_SCENE:
            app->switchScene(binding->scene, false);
            break;
        case CLICK_AUTO:
            app->setAutoCamera(!app->autoCamera_, false);
            app->el("autoBtn").call<void>("blur");
            break;
        case CLICK_QUALITY:
            app->cycleQuality();
            app->el("qualityBtn").call<void>("blur");
            break;
        case CLICK_PAUSE:
            app->setPaused(!app->paused_, false);
            app->el("pauseBtn").call<void>("blur");
            break;
        case CLICK_FULLSCREEN:
            app->toggleFullscreen();
            app->el("fullscreenBtn").call<void>("blur");
            break;
        case CLICK_HIDE:
            app->setHudHidden(true);
            app->el("hideBtn").call<void>("blur");
            break;
        case CLICK_RESTORE:
            app->setHudHidden(false);
            break;
        case CLICK_RETRY:
            EM_ASM({ try { location.reload(); } catch (_) {} });
            break;
        case CLICK_LAUNCH:
            app->el("launchBtn").call<void>("blur");
            app->startFlightMode();
            break;
        case CLICK_STAGE:
            if (app->flight_ && app->flightMode_) app->flight_->stage();
            app->el("stageBtn").call<void>("blur");
            break;
        case CLICK_ABORT:
            app->el("flightAbort").call<void>("blur");
            app->resetFlightMode();
            break;
        case CLICK_CONTINUE:
            app->continueFlight();
            break;
        case CLICK_PAD:
            app->el("resultPadBtn").call<void>("blur");
            app->resetFlightMode();
            break;
        case CLICK_ORBIT_PILOT:
            app->el("orbitBtn").call<void>("blur");
            app->startOrbitControl();
            break;
        case CLICK_ORBIT_EXIT:
            app->el("orbitExitBtn").call<void>("blur");
            app->stopOrbitControl();
            break;
        case CLICK_ORBIT_BURN:
            if (OrbitPodController* controller = app->orbitController()) controller->toggleEngine();
            app->el("orbitBurnBtn").call<void>("blur");
            break;
        case CLICK_ORBIT_MAP:
            app->el("orbitMapBtn").call<void>("blur");
            app->toggleOrbitMap();
            break;
    }
    app->syncHookFacade();
    return false;
}

bool mouseDownCb(int, const EmscriptenMouseEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return false;
    if (event && event->button != 0) return false;
    app->cancelTransitionForControl();
    app->dragging_ = true;
    app->dragX_ = event ? event->clientX : 0;
    app->dragY_ = event ? event->clientY : 0;
    app->body_["classList"].call<void>("add", std::string("dragging"));
    return true;
}

bool mouseMoveCb(int, const EmscriptenMouseEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app || !app->dragging_ || !event) return false;
    const double dx = static_cast<double>(event->clientX) - app->dragX_;
    const double dy = static_cast<double>(event->clientY) - app->dragY_;
    app->dragX_ = event->clientX;
    app->dragY_ = event->clientY;
    app->user_.yaw -= static_cast<float>(dx) * 0.0031f;
    app->user_.yaw = std::atan2(std::sin(app->user_.yaw), std::cos(app->user_.yaw));
    app->user_.pitch = clampf(app->user_.pitch + static_cast<float>(dy) * 0.0025f, -1.4f, 1.4f);
    return false;
}

bool mouseUpCb(int, const EmscriptenMouseEvent*, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app || !app->dragging_) return false;
    app->dragging_ = false;
    app->body_["classList"].call<void>("remove", std::string("dragging"));
    return false;
}

bool wheelCb(int, const EmscriptenWheelEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app || !event) return false;
    app->cancelTransitionForControl();
    const double zoom = static_cast<double>(app->user_.zoom) * std::exp(static_cast<double>(event->deltaY) * 0.00082);
    app->user_.zoom = static_cast<float>(std::min(1.85, std::max(0.55, zoom)));
    return true;
}

bool dblClickCb(int, const EmscriptenMouseEvent*, void* userData) {
    App* app = static_cast<App*>(userData);
    if (app) app->resetView();
    return false;
}

bool contextMenuCb(int, const EmscriptenMouseEvent*, void*) {
    return true;
}

bool keyDownCb(int, const EmscriptenKeyboardEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app || !event) return false;
    // Avoid interfering with focused INPUT/TEXTAREA/SELECT elements.
    if (app->activeElementIsTextInput()) return false;

    const std::string code(event->code);
    const std::string key(event->key);

    if (app->flightMode_) {
        if (app->resultOpen_) {
            if (code == "Escape") {
                if (app->el("continueFlightBtn")["hidden"].as<bool>()) app->resetFlightMode();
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
            } else if (code == "Backspace") {
                app->resetFlightMode();
            } else if (code == "Escape") {
                app->setPaused(!app->paused_, false);
            } else if (code == "KeyH") {
                app->setHudHidden(!app->bodyHas("hud-hidden"));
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
                else if (code == "KeyH") app->setHudHidden(!app->bodyHas("hud-hidden"));
                else if (code == "KeyM") app->toggleOrbitMap();
            }
            app->syncHookFacade();
            if (isOrbitHeldKey(code) || isOrbitDiscreteKey(code)) return true;
            return false;
        }
    }

    if (event->ctrlKey || event->metaKey || event->altKey) return false;
    if (code == "Space") {
        if (app->activeElementClosest("button, a")) return false;
        app->setPaused(!app->paused_, false);
        return true;
    }
    if (event->repeat) return false;
    std::string k = key;
    for (char& c : k) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (k.size() == 1 && k[0] >= '1' && k[0] <= '9') {
        const std::vector<CameraPreset>& list = app->presets();
        const size_t index = size_t(k[0] - '1');
        if (index < list.size()) app->setPreset(list[index].id, false, false);
    }
    else if (k == "a") app->setAutoCamera(!app->autoCamera_, false);
    else if (k == "q") app->cycleQuality();
    else if (k == "f") app->toggleFullscreen();
    else if (k == "h") app->setHudHidden(!app->bodyHas("hud-hidden"));
    else if (k == "m" && app->orbitActive()) app->toggleOrbitMap();
    else if (k == "r") app->resetView();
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
    return false;
}

bool fullscreenChangeCb(int, const EmscriptenFullscreenChangeEvent* event, void* userData) {
    App* app = static_cast<App*>(userData);
    if (!app) return false;
    app->el("fullscreenBtn").call<void>("setAttribute", std::string("aria-pressed"),
        (event && event->isFullscreen) ? std::string("true") : std::string("false"));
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
void appFlightUpdate(val dt, val time) {
    if (g_app) g_app->debugFlightUpdate(dt.as<double>(), time.as<double>());
}
void appFlightStage() {
    if (g_app) g_app->debugFlightStage();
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
    emscripten::function("pookooAppFlightUpdate", &appFlightUpdate);
    emscripten::function("pookooAppFlightStage", &appFlightStage);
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
