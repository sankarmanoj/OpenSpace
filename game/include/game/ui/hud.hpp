// Long Ascent — in-engine instrument HUD.
//
// Everything in this interface is drawn by the game engine into an RGBA
// texture and composited by Pookoo's WebGPU overlay pass. The browser no
// longer owns any visible interface controls.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "game/core/camera_preset.hpp"
#include "game/flight/flight.hpp"

namespace game {

class OrbitPodController;

enum class HudAction {
    None,
    SceneMeridian,
    SceneOrbit,
    Auto,
    Quality,
    Pause,
    Fullscreen,
    HideHud,
    RestoreHud,
    Launch,
    OrbitPilot,
    CameraPreset,
    Stage,
    Abort,
    ContinueFlight,
    ReturnToPad,
    OrbitExit,
    OrbitBurn,
    OrbitMap
};

struct HudHit {
    HudAction action = HudAction::None;
    int param = -1;
    bool blocked = false;
};

struct HudButtonInfo {
    HudAction action = HudAction::None;
    int param = -1;
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

const char* hudActionName(HudAction action);

struct HudFrame {
    int width = 1;
    int height = 1;
    double nowMs = 0.0;
    float sceneTime = 0.0f;

    bool ready = false;
    bool paused = false;
    bool autoCamera = true;
    bool flightMode = false;
    bool orbitControlMode = false;
    bool orbitMapMode = false;
    bool resultOpen = false;
    bool resultSuccess = false;
    bool hudHidden = false;
    bool spaceMode = false;
    bool hasFlight = false;

    std::string sceneId = "meridian";
    std::string statusLabel = "Live";
    std::string qualityLabel = "High";
    std::string resultDetail;

    const CameraPreset* currentPreset = nullptr;
    const std::vector<CameraPreset>* presets = nullptr;
    const OrbitPodController* orbit = nullptr;

    FlightHudState flight;
    FlightAttitude attitude;
    FlightSummary summary;
    NavballState navball;

    std::string flightEventTitle;
    std::string flightEventDetail;
    std::string flightEventType;
    float flightEventAlpha = 0.0f;
    std::string orbitEventTitle;
    std::string orbitEventDetail;
    std::string orbitEventType;
    float orbitEventAlpha = 0.0f;

    std::string toastText;
    float toastAlpha = 0.0f;

    // Boot / transition overlay, driven by App while the scene comes up.
    bool booting = false;
    float bootProgress = 0.0f;
    std::string bootKicker;

    // Engine telemetry shown tiny in the dock.
    float fps = 0.0f;
    int pixelWidth = 0;
    int pixelHeight = 0;
    float triangles = 0.0f;
    std::string shadowLabel;
};

class Hud {
public:
    Hud();
    ~Hud();

    Hud(const Hud&) = delete;
    Hud& operator=(const Hud&) = delete;

    /** CSS layout size and the resolution scalar used for the UI texture. */
    void resize(int cssWidth, int cssHeight, float pixelScale);

    /**
     * Re-render the interface if its cadence has elapsed or it was invalidated.
     * Returns true when the HUD bitmap changed and should be uploaded.
     */
    bool update(const HudFrame& frame, double nowMs);

    const std::vector<uint8_t>& pixels() const;
    int textureWidth() const;
    int textureHeight() const;

    void invalidate();

    /** Pointer input, in CSS pixels relative to the canvas. */
    HudHit hitTest(float x, float y) const;
    HudHit pointerDown(float x, float y);
    HudHit pointerUp(float x, float y);
    void pointerCancel();
    void pointerMove(float x, float y);
    void pointerLeave();
    bool pointerBlocking(float x, float y) const;
    bool hovered() const;

    /** Button rectangles from the last painted frame (CSS pixels). */
    std::vector<HudButtonInfo> buttonInfos() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace game
