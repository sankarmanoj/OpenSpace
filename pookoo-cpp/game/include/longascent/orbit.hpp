// Long Ascent — Rocket Pod in Orbit scene (C++ game code).
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "longascent/flight.hpp"
#include "longascent/meridian.hpp"
#include "pookoo/scene.hpp"

namespace longascent {

/** Low orbit altitude above the 600 km globe, in metres. */
inline constexpr float ORBIT_ALTITUDE = 40000.0f;

class OrbitPodController;

struct OrbitWorld {
    Scene* scene = nullptr;
    PlanetHandles planet;
    Node* planetRoot = nullptr;
    Node* podRoot = nullptr;
    Node* earthSpin = nullptr;
    Node* engineFlame = nullptr;
    int engineLightIndex = -1;
    Material* beaconMaterial = nullptr;
    OrbitPodController* controller = nullptr;
};

struct OrbitEvent {
    std::string type;
    std::string title;
    std::string detail;
};

/**
 * Manual control for RP-01: RCS attitude hold/SAS, main-engine burns, RCS
 * translation and time warp on a simplified two-body orbit around the 600 km
 * globe. The transfer is restricted to the pod's orbital plane, matching the
 * planar framing of the scene.
 */
class OrbitPodController {
public:
    explicit OrbitPodController(OrbitWorld* world);

    void setEventCallback(std::function<void(const OrbitEvent&)> cb);
    void update(float dt);
    void setActive(bool on);
    bool active() const { return active_; }

    /** Restore a circular 40 km orbit, full propellant and an idle engine. */
    void resetOrbit();

    // Inputs.
    void setAttitudeInput(float pitch, float yaw, float roll);
    void setThrottleInput(bool up, bool down);
    void setTranslateInput(float forward, float right, float up);
    void setThrottle(float value);
    void toggleEngine();
    void toggleSas();
    void cycleSasMode();
    void toggleRcs();
    void stepTimeWarp(int direction);

    // HUD queries.
    float altitude() const;
    float speed() const;
    bool orbitBound() const;
    float apoapsisAltitude() const;
    float periapsisAltitude() const;
    float orbitalPeriod() const;
    float throttle() const { return throttle_; }
    float propellant() const { return propellant_; }
    float propellantFraction() const;
    float mass() const { return dryMass_ + propellant_; }
    float missionTime() const { return missionTime_; }
    bool engineOn() const { return engineOn_; }
    bool sasOn() const { return sasOn_; }
    int sasMode() const { return sasMode_; }
    const char* sasModeLabel() const;
    bool rcsOn() const { return rcsOn_; }
    float timeWarp() const;
    float thrustAcceleration() const;
    NavballState navballState() const;
    FlightAttitude attitudeInfo() const;
    Quat orientation() const { return q_; }

private:
    struct Controls {
        float pitch = 0.0f;
        float yaw = 0.0f;
        float roll = 0.0f;
        float forward = 0.0f;
        float right = 0.0f;
        float up = 0.0f;
        bool throttleUp = false;
        bool throttleDown = false;
    };

    struct Elements {
        bool bound = true;
        float eccentricity = 0.0f;
        float semiMajor = 0.0f;
        float apoapsisRadius = 0.0f;
        float periapsisRadius = 0.0f;
        float period = 0.0f;
    };

    Elements elements() const;
    void updateAttitude(float h);
    bool sasTarget(Vec3* out) const;
    bool integrateOrbit(float h, float radialAccel, float tangentialAccel);
    void updateVisuals(float dt);
    void resetOrbitState();
    void clearControls();
    void emit(const std::string& type, const std::string& title, const std::string& detail);

    OrbitWorld* world_ = nullptr;
    Scene* scene_ = nullptr;
    Node* podRoot_ = nullptr;
    Node* earthSpin_ = nullptr;
    Node* flame_ = nullptr;
    int engineLightIndex_ = -1;

    bool active_ = false;
    float idleTime_ = 0.0f;
    float earthPhase_ = 0.0f;

    Quat q_{0.0f, 0.0f, 0.0f, 1.0f};
    Vec3 omega_{0.0f, 0.0f, 0.0f};

    // Planar orbit state: radius, radial velocity, prograde velocity and the
    // accumulated prograde angle (used for the apparent Earth rotation).
    float r_ = PLANET_RADIUS + ORBIT_ALTITUDE;
    float vr_ = 0.0f;
    float vt_ = 0.0f;
    float theta_ = 0.0f;

    float missionTime_ = 0.0f;
    float throttle_ = 1.0f;
    bool engineOn_ = false;
    float propellant_ = 430.0f;
    float dryMass_ = 12570.0f;
    float initialPropellant_ = 430.0f;
    bool sasOn_ = true;
    int sasMode_ = 1;
    bool rcsOn_ = false;
    int warpIndex_ = 0;
    float burnLevel_ = 0.0f;
    bool lowPropellantWarned_ = false;
    Controls controls_;
    std::function<void(const OrbitEvent&)> onEvent_;
};

/** Builds the free-flying rocket pod scene in low Earth orbit. Caller owns the returned world. */
OrbitWorld* buildOrbitScene();

/** Camera framings for the orbit scene. */
const std::vector<CameraPreset>& orbitCameraPresets();

} // namespace longascent
