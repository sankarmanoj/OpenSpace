// Long Ascent — manual RCS/orbit controller for the Rocket Pod in Orbit scene.
#pragma once

#include <functional>
#include <string>

#include "game/flight/flight.hpp"
#include "game/core/world_constants.hpp"
#include "game/scenes/orbit/orbit_display.hpp"
#include "pookoo/scene.hpp"

namespace game {

class OrbitScene;

/** Low orbit altitude above the 600 km globe, in metres. */
inline constexpr float ORBIT_ALTITUDE = 40000.0f;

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
    explicit OrbitPodController(OrbitScene& scene);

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
    /** Snapshot of the current projected orbit for the orbit-map view. */
    OrbitDisplay orbitDisplay() const;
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
    pookoo::Quat orientation() const { return q_; }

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
    bool sasTarget(pookoo::Vec3* out) const;
    bool integrateOrbit(float h, float radialAccel, float tangentialAccel);
    void updateVisuals(float dt);
    void resetOrbitState();
    void clearControls();
    void emit(const std::string& type, const std::string& title, const std::string& detail);

    OrbitScene* scene_ = nullptr;
    pookoo::Scene* engineScene_ = nullptr;
    pookoo::Node* podRoot_ = nullptr;
    pookoo::Node* earthSpin_ = nullptr;
    pookoo::Node* flame_ = nullptr;
    int engineLightIndex_ = -1;

    bool active_ = false;
    float idleTime_ = 0.0f;
    float earthPhase_ = 0.0f;

    pookoo::Quat q_{0.0f, 0.0f, 0.0f, 1.0f};
    pookoo::Vec3 omega_{0.0f, 0.0f, 0.0f};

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

} // namespace game
