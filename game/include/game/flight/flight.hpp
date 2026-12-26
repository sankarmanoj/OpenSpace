// Long Ascent — manual launch flight controller and navball (C++ game code).
#pragma once

#include <array>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "game/core/world_constants.hpp"
#include "game/objects/rocket/rocket.hpp"
#include "game/scenes/orbit/orbit_display.hpp"
#include "pookoo/canvas2d.hpp"
#include "pookoo/math.hpp"

namespace game {

using namespace pookoo;

class MeridianScene;
class NeridPlanet;

inline constexpr float TARGET_ALTITUDE = 100000.0f;

struct FlightEvent {
    std::string type;
    std::string title;
    std::string detail;
};

using FlightEventCallback = std::function<void(const FlightEvent&)>;

struct FuelState {
    bool attached = true;
    bool active = false;
    float fraction = 0.0f;
    float prop = 0.0f;
    float propMax = 0.0f;
};

struct FlightFuel {
    FuelState boosters;
    FuelState core;
    FuelState upper;
};

/** Per-propulsion-stage readout for the KSP-style staging stack. */
struct StageDeltaV {
    float deltaV = 0.0f;      // remaining ideal delta-v (m/s)
    float propellant = 0.0f;  // remaining propellant fraction, 0..1
    bool attached = true;
    bool active = false;
};

struct StageState {
    int index = 0;
    int total = 3;
    int number = 1;
    std::string label;
    std::string shortName;
    std::string hint;
    bool canStage = false;
    std::string nextId;
};

struct FlightHudState {
    std::string phase;
    float altitude = 0.0f;
    float verticalSpeed = 0.0f;
    float speed = 0.0f;
    float downrange = 0.0f;
    float twr = 0.0f;
    float mass = 0.0f; // tonnes
    float throttle = 1.0f;
    float missionTime = 0.0f;
    float timeWarp = 1.0f;
    bool sasOn = false;
    int sasMode = 0;
    std::string sasModeLabel;
    bool rcsOn = false;
    FlightFuel fuel;
    StageState stage;
    float thrust = 0.0f;
    bool engineOn = false;
    float apoapsis = 0.0f;
    float timeToApoapsis = 0.0f;
    bool apexEscape = false;
    bool apexPast = false;
    bool launched = false;
    bool crashed = false;
    bool spaceReached = false;
    float target = TARGET_ALTITUDE;
    float maxQPeak = 0.0f;
    float gForce = 1.0f;      // proper acceleration in g
    float deltaVTotal = 0.0f; // ideal remaining vehicle delta-v (m/s)
    std::array<StageDeltaV, 3> stageParts{}; // boosters, core, upper
};

struct FlightAttitude {
    float pitchDeg = 0.0f;
    bool hasHeading = false;
    float headingDeg = 0.0f;
    Vec3 nose{0, 1, 0};
};

struct FlightSummary {
    float missionTime = 0.0f;
    float maxAltitude = 0.0f;
    float maxSpeed = 0.0f;
    float maxQ = 0.0f;
    float altitude = 0.0f;
    bool crashed = false;
    bool spaceReached = false;
};

struct BallisticApex {
    float altitude = 0.0f;
    float seconds = 0.0f;
    bool escape = false;
    bool past = false;
};

struct NavballState {
    Quat q{0, 0, 0, 1};
    Vec3 velocity{0, 0, 0};
    float speed = 0.0f;
    bool sasOn = false;
    int sasMode = 0;
    float altitude = 0.0f;
    bool launched = false;
    bool crashed = false;
};

class RocketFlight {
public:
    explicit RocketFlight(MeridianScene& scene, FlightEventCallback onEvent = {});
    void setEventCallback(FlightEventCallback onEvent) { onEvent_ = std::move(onEvent); }

    // Lifecycle.
    void reset();
    void begin();
    void update(float dt, float time);
    bool stage();
    void ignite();

    // Inputs.
    void setThrottle(float value);
    void setThrottleInput(bool up, bool down);
    void setAttitudeInput(float pitch, float yaw, float roll);
    void toggleSas();
    void cycleSasMode();
    void toggleRcs();
    void stepTimeWarp(int direction);

    // HUD queries.
    FlightHudState getHudState();
    FlightAttitude getAttitudeInfo();
    NavballState getNavballState();
    FlightSummary getSummary();
    BallisticApex ballisticApex() const;
    /** Projected ascent orbit in the map's planar radial/prograde frame. */
    OrbitDisplay orbitDisplay() const;
    StageState stageInfo() const;
    FlightFuel getFuel() const;

    // State read by the application shell.
    Vec3 pos{0, 0, 0};
    Vec3 vel{0, 0, 0};
    Quat q{0, 0, 0, 1};
    float altitude = 0.0f;
    bool launched = false;
    bool crashed = false;
    bool spaceReached = false;
    bool armed = false;
    bool active = false;
    bool sasOn = false;
    int sasMode = 0;
    bool rcsOn = false;
    float throttle = 1.0f;
    float missionTime = 0.0f;
    float timeWarp() const;
    bool timeWarpBlocked() const;

    // Read-only state for the diagnostics/test hook facade.
    bool planetViewActive() const { return planetView_; }
    int currentStageIndex() const { return stageIndex_; }
    float peakQ() const { return maxQPeak_; }
    bool liftoffFlag() const { return flags_.liftoff; }
    bool towerFlag() const { return flags_.tower; }
    bool maxQFlag() const { return flags_.maxQ; }
    bool spaceFlag() const { return flags_.space; }
    bool crashFlag() const { return flags_.crash; }
    bool boostersAttached() const { return boosters_.attached; }
    bool boostersActive() const { return boosters_.active; }
    bool coreAttached() const { return core_.attached; }
    bool coreActive() const { return core_.active; }
    bool upperAttached() const { return upper_.attached; }
    bool upperActive() const { return upper_.active; }

private:
    struct Part {
        std::string key;
        float dry = 0.0f;
        float prop = 0.0f;
        float propMax = 0.0f;
        float thrust = 0.0f;
        float isp = 0.0f;
        std::string label;
        std::vector<Node*> nodes;
        std::vector<Node*> flames;
        std::vector<Vec3> exits;
        std::vector<Vec3> homes;
        float refY = 0.0f;
        bool attached = true;
        bool active = false;
        float spool = 0.0f;
    };
    struct Debris {
        Node* node = nullptr;
        Vec3 pos{0, 0, 0};
        Vec3 vel{0, 0, 0};
        Quat q{0, 0, 0, 1};
        Vec3 omega{0, 0, 0};
    };
    struct HistoryPoint {
        float t = 0.0f;
        Vec3 pos{0, 0, 0};
        bool hasPos = false;
        bool firing = false;
    };

    void makePart(Part& part, const std::string& key, const std::string& label,
                  float dry, float prop, float thrust, float isp, float refY);
    void configureSmoke();
    void clearSmoke();
    void emit(const std::string& type, const std::string& title, const std::string& detail);
    void consumeContinuousControls(float dt);
    void step(float h);
    void updateAttitude(float h);
    bool sasTarget(Vec3* out) const;
    float computeComY() const;
    float currentMass() const;
    float currentThrust() const;
    void updateRootTransform();
    bool primaryExit(Vec3* out) const;
    bool engineWorldPosition(Vec3* out) const;
    void pushHistory(float time);
    bool sampleHistory(float time, Vec3* pos, bool* firing) const;
    void updateSmoke(float time);
    void updateFlames(float dt);
    void setFlame(Node* node, bool visible);
    void updateEngineLight();
    void applyEnvironment();
    void updateDebris(float dt);
    float groundAt(float x, float z) const;
    void checkCollision();
    void handleCrash(const std::string& detail);
    void checkEvents();
    void jettisonBoosters();
    void jettisonCore();
    void setPartDetached(Part& part);
    void updateComReference();
    void detachNode(Node* node, const Vec3& exit, const Vec3& kick, float spinScale, float spinY);

    MeridianScene* owner_ = nullptr;
    Scene* scene_ = nullptr;
    RocketHandles rocket_;
    Node* environmentRoot_ = nullptr;
    NeridPlanet* planet_ = nullptr;
    FxSystem* smoke_ = nullptr;
    PointLight* light_ = nullptr;
    FlightEventCallback onEvent_;

    Part boosters_;
    Part core_;
    Part upper_;
    std::vector<Debris> debris_;
    std::vector<HistoryPoint> history_;

    float skyIntensity_ = 0.0f;
    float cloudCoverage_ = 0.0f;
    float cloudDensity_ = 0.0f;
    float cirrus_ = 0.0f;
    float starIntensity_ = 0.0f;
    Vec3 fogColor_{0, 0, 0};
    float fogDensity_ = 0.0f;
    float cameraFar_ = 24000.0f;
    PointLight originalLight_;
    bool hasOriginalLight_ = false;

    // Current state.
    Vec3 omega_{0, 0, 0};
    float comY_ = 0.0f;
    float altZero_ = 0.0f;
    float sceneTime_ = 0.0f;
    float launchSceneTime_ = 0.0f;
    bool hasLaunchSceneTime_ = false;
    float padClearTime_ = 0.0f;
    bool hasPadClearTime_ = false;
    bool planetView_ = false;
    float planetBlend_ = 0.0f;
    int stageIndex_ = 0;
    float maxQPeak_ = 0.0f;
    float maxQ_ = 0.0f;
    float maxAltitude_ = 0.0f;
    float maxSpeed_ = 0.0f;
    int warpIndex_ = 0;
    struct Flags {
        bool liftoff = false;
        bool tower = false;
        bool maxQ = false;
        bool space = false;
        bool crash = false;
    } flags_;
    struct Controls {
        float pitch = 0.0f;
        float yaw = 0.0f;
        float roll = 0.0f;
        bool throttleUp = false;
        bool throttleDown = false;
    } controls_;
};

} // namespace game
