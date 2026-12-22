// Long Ascent — manual RCS/orbit controller for the Rocket Pod in Orbit scene.
#include "game/scenes/orbit/orbit_controller.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "game/objects/rocket_pod/rocket_pod.hpp"
#include "game/scenes/orbit/orbit_scene.hpp"
#include "orbit_constants.hpp"
#include "pookoo/math.hpp"
#include "pookoo/scene.hpp"

namespace game {
namespace {

using namespace pookoo;

// Orbit-control tuning. The 430 kg main-engine load gives RP-01 about
// 112 m/s of ideal delta-v, enough to raise the orbit without being able to
// leave the planet's gravity well; the engine burns for roughly 2.4 minutes.
constexpr float ORBIT_G0 = 9.80665f;
constexpr float ORBIT_MU = ORBIT_G0 * PLANET_RADIUS * PLANET_RADIUS;
constexpr float ORBIT_ENGINE_THRUST = 10000.0f;
constexpr float ORBIT_ENGINE_ISP = 340.0f;
constexpr float ORBIT_DRY_MASS = 12570.0f;
constexpr float ORBIT_PROPELLANT = 430.0f;
constexpr float ORBIT_RCS_ACCEL = 0.22f;
constexpr float ORBIT_THROTTLE_RATE = 0.72f;
constexpr float ORBIT_MIN_SAFE_ALTITUDE = 8000.0f;
constexpr float ORBIT_PITCH_ACCEL = 0.46f;
constexpr float ORBIT_YAW_ACCEL = 0.46f;
constexpr float ORBIT_ROLL_ACCEL = 0.95f;
constexpr float ORBIT_PITCH_RATE = 0.55f;
constexpr float ORBIT_YAW_RATE = 0.55f;
constexpr float ORBIT_ROLL_RATE = 0.90f;
constexpr float ORBIT_MANUAL_DAMPING = 0.95f;
constexpr float ORBIT_SAS_RESPONSE = 5.0f;
constexpr float ORBIT_SAS_MAX_RATE = 0.85f;
constexpr float ORBIT_SAS_GAIN = 2.1f;
constexpr float ORBIT_WARP_STEPS[] = {1.0f, 5.0f, 20.0f, 100.0f};
constexpr int ORBIT_WARP_COUNT = int(sizeof(ORBIT_WARP_STEPS) / sizeof(ORBIT_WARP_STEPS[0]));

const char* const ORBIT_SAS_LABELS[] = {
    "STABILITY", "PROGRADE", "RETROGRADE", "RADIAL OUT", "RADIAL IN",
};

Quat orbitRotateByBodyOmega(const Quat& q, const Vec3& omega, float h) {
    const float half = h * 0.5f;
    const Quat dq = quatMultiply(q, Quat{omega.x * half, omega.y * half, omega.z * half, 0.0f});
    return quatNormalize(Quat{q.x + dq.x, q.y + dq.y, q.z + dq.z, q.w + dq.w});
}

Quat quatFromEulerYXZ(const Vec3& euler) {
    const Quat qy = quatFromAxisAngle({0.0f, 1.0f, 0.0f}, euler.y);
    const Quat qx = quatFromAxisAngle({1.0f, 0.0f, 0.0f}, euler.x);
    const Quat qz = quatFromAxisAngle({0.0f, 0.0f, 1.0f}, euler.z);
    return quatNormalize(quatMultiply(quatMultiply(qy, qx), qz));
}

} // namespace

OrbitPodController::OrbitPodController(OrbitScene& scene)
    : scene_(&scene),
      engineScene_(&scene.scene()),
      podRoot_(&scene.pod()),
      earthSpin_(scene.earthSpin()),
      flame_(scene.pod().engineFlame()),
      engineLightIndex_(scene.engineLightIndex()) {
    dryMass_ = ORBIT_DRY_MASS;
    initialPropellant_ = ORBIT_PROPELLANT;
    resetOrbitState();
    if (flame_) flame_->visible = false;
}

void OrbitPodController::setEventCallback(std::function<void(const OrbitEvent&)> cb) {
    onEvent_ = std::move(cb);
}

void OrbitPodController::emit(const std::string& type, const std::string& title,
                              const std::string& detail) {
    if (onEvent_) onEvent_(OrbitEvent{type, title, detail});
}

void OrbitPodController::clearControls() {
    controls_ = Controls{};
}

void OrbitPodController::resetOrbitState() {
    r_ = PLANET_RADIUS + ORBIT_ALTITUDE;
    vr_ = 0.0f;
    vt_ = std::sqrt(ORBIT_MU / r_);
    theta_ = 0.0f;
    missionTime_ = 0.0f;
    throttle_ = 1.0f;
    engineOn_ = false;
    propellant_ = initialPropellant_;
    sasOn_ = true;
    sasMode_ = 1;
    rcsOn_ = false;
    warpIndex_ = 0;
    burnLevel_ = 0.0f;
    lowPropellantWarned_ = false;
    clearControls();
}

void OrbitPodController::resetOrbit() {
    if (!active_) return;
    resetOrbitState();
    emit("orbit", "ORBIT RESET", "Circular 40 km orbit and full propellant restored");
}

void OrbitPodController::setActive(bool on) {
    if (on == active_) return;
    if (on) {
        if (podRoot_) {
            // Continue from the decorative pose the camera last saw instead of
            // snapping to a new attitude when control is taken.
            q_ = quatFromEulerYXZ(podRoot_->rotation);
        } else {
            q_ = quatIdentity();
        }
        omega_ = {0.0f, 0.0f, 0.0f};
        clearControls();
        throttle_ = 1.0f;
        engineOn_ = false;
        warpIndex_ = 0;
        rcsOn_ = false;
        sasOn_ = true;
        sasMode_ = 1;
        burnLevel_ = 0.0f;
        active_ = true;
        if (flame_) flame_->visible = false;
        if (engineScene_ && engineLightIndex_ >= 0 && engineLightIndex_ < int(engineScene_->pointLights.size())) {
            engineScene_->pointLights[size_t(engineLightIndex_)].intensity = 0.0f;
        }
    } else {
        active_ = false;
        engineOn_ = false;
        warpIndex_ = 0;
        omega_ = {0.0f, 0.0f, 0.0f};
        clearControls();
        burnLevel_ = 0.0f;
        if (flame_) flame_->visible = false;
        if (engineScene_ && engineLightIndex_ >= 0 && engineLightIndex_ < int(engineScene_->pointLights.size())) {
            engineScene_->pointLights[size_t(engineLightIndex_)].intensity = 0.0f;
        }
        if (podRoot_) {
            podRoot_->hasQuaternion = false;
            podRoot_->position = {0.0f, altitude(), 0.0f};
            podRoot_->rotation = {orbit::POD_PITCH_START,
                                  orbit::POD_YAW_START + idleTime_ * orbit::POD_YAW_RATE,
                                  orbit::POD_ROLL_START +
                                      std::sin(idleTime_ * orbit::POD_IDLE_ROLL_RATE) * orbit::POD_IDLE_ROLL_AMPLITUDE};
        }
        if (earthSpin_) earthSpin_->rotation.y = orbit::EARTH_SPIN_START + earthPhase_;
    }
}

void OrbitPodController::setAttitudeInput(float pitch, float yaw, float roll) {
    controls_.pitch = clampf(pitch, -1.0f, 1.0f);
    controls_.yaw = clampf(yaw, -1.0f, 1.0f);
    controls_.roll = clampf(roll, -1.0f, 1.0f);
}

void OrbitPodController::setThrottleInput(bool up, bool down) {
    controls_.throttleUp = up;
    controls_.throttleDown = down;
}

void OrbitPodController::setTranslateInput(float forward, float right, float up) {
    controls_.forward = clampf(forward, -1.0f, 1.0f);
    controls_.right = clampf(right, -1.0f, 1.0f);
    controls_.up = clampf(up, -1.0f, 1.0f);
}

void OrbitPodController::setThrottle(float value) {
    throttle_ = clampf(value, 0.0f, 1.0f);
}

void OrbitPodController::toggleEngine() {
    if (!active_) return;
    if (engineOn_) {
        engineOn_ = false;
        emit("cut", "MAIN ENGINE CUTOFF", "RP-01 coasting on its current orbit");
        return;
    }
    if (propellant_ <= 0.01f) {
        emit("warn", "PROPELLANT DEPLETED", "Reset the orbit to refuel the main engine");
        return;
    }
    if (throttle_ <= 0.01f) throttle_ = 1.0f;
    engineOn_ = true;
    warpIndex_ = 0;
    const int pct = int(std::floor(throttle_ * 100.0f + 0.5f));
    emit("burn", "MAIN ENGINE IGNITION",
         "Throttle " + std::to_string(pct) + "%" + " \xC2\xB7 " + std::string(sasModeLabel()));
}

void OrbitPodController::toggleSas() {
    sasOn_ = !sasOn_;
    emit("sas", std::string("SAS ") + (sasOn_ ? "ON" : "OFF"), sasOn_ ? sasModeLabel() : "");
}

void OrbitPodController::cycleSasMode() {
    sasMode_ = (sasMode_ + 1) % 5;
    sasOn_ = true;
    emit("sas", std::string("SAS \xC2\xB7 ") + sasModeLabel(), "");
}

void OrbitPodController::toggleRcs() {
    rcsOn_ = !rcsOn_;
    emit("rcs", std::string("RCS ") + (rcsOn_ ? "ON" : "OFF"),
         rcsOn_ ? "Arrow keys translate RP-01" : "");
}

float OrbitPodController::timeWarp() const {
    if (warpIndex_ < 0) return ORBIT_WARP_STEPS[0];
    if (warpIndex_ >= ORBIT_WARP_COUNT) return ORBIT_WARP_STEPS[ORBIT_WARP_COUNT - 1];
    return ORBIT_WARP_STEPS[warpIndex_];
}

void OrbitPodController::stepTimeWarp(int direction) {
    if (!active_ || direction == 0) return;
    if (direction > 0 && engineOn_ && throttle_ > 0.002f) {
        emit("warp", "CUT ENGINE TO WARP", "Main engine must be off before accelerating orbit time");
        return;
    }
    const int next = std::max(0, std::min(ORBIT_WARP_COUNT - 1, warpIndex_ + (direction > 0 ? 1 : -1)));
    if (next == warpIndex_) return;
    warpIndex_ = next;
    const int warp = int(std::floor(timeWarp() + 0.5f));
    emit("warp", "TIME WARP \xC3\x97" + std::to_string(warp),
         "Orbital time acceleration; attitude control stays real-time");
}

float OrbitPodController::altitude() const { return r_ - PLANET_RADIUS; }

float OrbitPodController::speed() const {
    return std::sqrt(vr_ * vr_ + vt_ * vt_);
}

float OrbitPodController::propellantFraction() const {
    if (initialPropellant_ <= 0.0f) return 0.0f;
    return clampf(propellant_ / initialPropellant_, 0.0f, 1.0f);
}

const char* OrbitPodController::sasModeLabel() const {
    return ORBIT_SAS_LABELS[(sasMode_ >= 0 && sasMode_ < 5) ? sasMode_ : 0];
}

float OrbitPodController::thrustAcceleration() const {
    if (!active_ || !engineOn_ || throttle_ <= 0.002f || propellant_ <= 0.0f) return 0.0f;
    return ORBIT_ENGINE_THRUST * throttle_ / std::max(dryMass_ + propellant_, 1.0f);
}

OrbitPodController::Elements OrbitPodController::elements() const {
    Elements e;
    const float rr = std::max(r_, 1.0f);
    const float v2 = vr_ * vr_ + vt_ * vt_;
    const float energy = 0.5f * v2 - ORBIT_MU / rr;
    if (energy >= -1e-4f) {
        e.bound = false;
        e.eccentricity = 1.0f;
        e.semiMajor = 0.0f;
        e.apoapsisRadius = 0.0f;
        e.periapsisRadius = rr;
        e.period = 0.0f;
        return e;
    }
    const float h = rr * vt_;
    e.bound = true;
    e.semiMajor = -ORBIT_MU / (2.0f * energy);
    const float eccSq = 1.0f + 2.0f * energy * h * h / (ORBIT_MU * ORBIT_MU);
    e.eccentricity = std::sqrt(std::max(0.0f, eccSq));
    e.apoapsisRadius = e.semiMajor * (1.0f + e.eccentricity);
    e.periapsisRadius = e.semiMajor * (1.0f - e.eccentricity);
    e.period = TAU * std::sqrt(e.semiMajor * e.semiMajor * e.semiMajor / ORBIT_MU);
    return e;
}

bool OrbitPodController::orbitBound() const { return elements().bound; }

float OrbitPodController::apoapsisAltitude() const {
    const Elements e = elements();
    return e.bound ? e.apoapsisRadius - PLANET_RADIUS : 0.0f;
}

float OrbitPodController::periapsisAltitude() const {
    const Elements e = elements();
    return e.periapsisRadius - PLANET_RADIUS;
}

float OrbitPodController::orbitalPeriod() const {
    const Elements e = elements();
    return e.bound ? e.period : 0.0f;
}

OrbitDisplay OrbitPodController::orbitDisplay() const {
    OrbitDisplay out;
    const Elements e = elements();
    out.bound = e.bound;
    out.radius = r_;
    out.eccentricity = e.eccentricity;
    out.semiMajor = e.semiMajor;
    out.apoapsisRadius = e.apoapsisRadius;
    out.periapsisRadius = e.periapsisRadius;
    if (e.bound) {
        // Eccentricity vector in the prograde/radial frame. Its direction is
        // the periapsis; its angle from the craft's current radial direction
        // sets how the projected orbital ellipse is rotated around the pod.
        const float rr = std::max(r_, 1.0f);
        const float ePrograde = -(rr * vr_ * vt_) / ORBIT_MU;
        const float eRadial = (rr * vt_ * vt_ - ORBIT_MU) / ORBIT_MU;
        if (e.eccentricity > 1e-5f) {
            out.periapsisAngle = std::atan2(ePrograde, eRadial);
        }
    }
    // The craft icon on the map follows the pose that is actually displayed.
    // Outside manual control the pod uses its idle Euler pose; while piloting
    // the quaternion is authoritative.
    Quat displayed = q_;
    if (!active_ && podRoot_) {
        displayed = podRoot_->hasQuaternion ? podRoot_->quaternion
                                            : quatFromEulerYXZ(podRoot_->rotation);
    }
    out.nose = quatRotate(displayed, Vec3{0.0f, 1.0f, 0.0f});
    return out;
}

NavballState OrbitPodController::navballState() const {
    NavballState out;
    out.q = q_;
    // RP-01's orbital plane uses +X for prograde and +Y for radial out. The
    // navball's prograde marker therefore aligns with the SAS PROGRADE target.
    out.velocity = {vt_, vr_, 0.0f};
    out.speed = speed();
    out.sasOn = sasOn_;
    out.sasMode = sasMode_;
    out.altitude = altitude();
    out.launched = true;
    out.crashed = false;
    return out;
}

FlightAttitude OrbitPodController::attitudeInfo() const {
    FlightAttitude out;
    const Vec3 nose = quatRotate(q_, Vec3{0.0f, 1.0f, 0.0f});
    const float h = std::hypot(nose.x, nose.z);
    out.nose = nose;
    out.pitchDeg = std::asin(clampf(nose.y, -1.0f, 1.0f)) * 180.0f / PI;
    if (h > 0.02f) {
        const float heading = std::atan2(nose.x, -nose.z) * 180.0f / PI;
        out.headingDeg = std::fmod(heading + 360.0f, 360.0f);
        out.hasHeading = true;
    }
    return out;
}

bool OrbitPodController::sasTarget(Vec3* out) const {
    const float sp = speed();
    if (sasMode_ == 1 || sasMode_ == 2) {
        if (sp < 5.0f) return false;
        const Vec3 prograde = {vt_ / sp, vr_ / sp, 0.0f};
        if (out) *out = sasMode_ == 1 ? prograde : v3Scale(prograde, -1.0f);
        return true;
    }
    if (sasMode_ == 3) {
        if (out) *out = Vec3{0.0f, 1.0f, 0.0f};
        return true;
    }
    if (sasMode_ == 4) {
        if (out) *out = Vec3{0.0f, -1.0f, 0.0f};
        return true;
    }
    return false;
}

void OrbitPodController::updateAttitude(float h) {
    if (h <= 0.0f) return;
    const float auth = rcsOn_ ? 1.15f : 1.0f;
    const float manual = std::fabs(controls_.pitch) + std::fabs(controls_.yaw) +
                         std::fabs(controls_.roll);
    if (!sasOn_) {
        const float tx = controls_.pitch * ORBIT_PITCH_ACCEL * auth;
        const float ty = controls_.roll * ORBIT_ROLL_ACCEL * auth;
        const float tz = -controls_.yaw * ORBIT_YAW_ACCEL * auth;
        const float d = std::exp(-ORBIT_MANUAL_DAMPING * h);
        omega_ = Vec3{omega_.x * d + tx * (1.0f - d) / ORBIT_MANUAL_DAMPING,
                      omega_.y * d + ty * (1.0f - d) / ORBIT_MANUAL_DAMPING,
                      omega_.z * d + tz * (1.0f - d) / ORBIT_MANUAL_DAMPING};
    } else if (manual > 0.001f) {
        // Manual input temporarily overrides a directional SAS hold; releasing
        // the keys lets SAS re-acquire prograde/retrograde/radial.
        const Vec3 target = {controls_.pitch * ORBIT_PITCH_RATE * auth,
                             controls_.roll * ORBIT_ROLL_RATE * auth,
                             -controls_.yaw * ORBIT_YAW_RATE * auth};
        const float k = 1.0f - std::exp(-ORBIT_SAS_RESPONSE * auth * h);
        omega_ = Vec3{lerpf(omega_.x, target.x, k), lerpf(omega_.y, target.y, k),
                      lerpf(omega_.z, target.z, k)};
    } else if (sasMode_ == 0) {
        const float k = 1.0f - std::exp(-ORBIT_SAS_RESPONSE * auth * h);
        omega_ = Vec3{lerpf(omega_.x, 0.0f, k), lerpf(omega_.y, 0.0f, k),
                      lerpf(omega_.z, 0.0f, k)};
    } else {
        Vec3 target;
        if (!sasTarget(&target)) {
            const float k = 1.0f - std::exp(-ORBIT_SAS_RESPONSE * 0.6f * h);
            omega_ = Vec3{lerpf(omega_.x, 0.0f, k), lerpf(omega_.y, 0.0f, k),
                          lerpf(omega_.z, 0.0f, k)};
        } else {
            const Vec3 nose = quatRotate(q_, Vec3{0.0f, 1.0f, 0.0f});
            const float dot = clampf(v3Dot(nose, target), -1.0f, 1.0f);
            const Vec3 cross = v3Cross(nose, target);
            const float sinv = v3Len(cross);
            const float angle = std::atan2(sinv, dot);
            Vec3 axis;
            if (sinv > 1e-4f) {
                axis = v3Scale(cross, 1.0f / sinv);
            } else if (dot > 0.0f) {
                axis = Vec3{1.0f, 0.0f, 0.0f};
            } else {
                axis = std::fabs(nose.x) < 0.8f ? v3Cross(nose, Vec3{1.0f, 0.0f, 0.0f})
                                                : v3Cross(nose, Vec3{0.0f, 0.0f, 1.0f});
                axis = v3Normalize(axis);
            }
            const Vec3 rotWorld = v3Scale(axis, angle);
            Vec3 desired = quatRotate(quatConjugate(q_), rotWorld);
            desired = v3Scale(desired, ORBIT_SAS_GAIN);
            const float mag = v3Len(desired);
            if (mag > ORBIT_SAS_MAX_RATE) desired = v3Scale(desired, ORBIT_SAS_MAX_RATE / mag);
            desired.y = 0.0f; // do not command roll in directional modes
            const float k = 1.0f - std::exp(-ORBIT_SAS_RESPONSE * auth * h);
            omega_ = Vec3{lerpf(omega_.x, desired.x, k), lerpf(omega_.y, desired.y * 0.4f, k),
                          lerpf(omega_.z, desired.z, k)};
        }
    }
    q_ = orbitRotateByBodyOmega(q_, omega_, h);
}

bool OrbitPodController::integrateOrbit(float h, float radialAccel, float tangentialAccel) {
    struct State {
        float r, vr, vt, theta;
    };
    const auto deriv = [&](const State& s, float out[4]) {
        out[0] = s.vr;
        out[1] = s.vt * s.vt / s.r - ORBIT_MU / (s.r * s.r) + radialAccel;
        out[2] = -s.vr * s.vt / s.r + tangentialAccel;
        out[3] = s.vt / s.r;
    };
    const State s0{r_, vr_, vt_, theta_};
    float k1[4], k2[4], k3[4], k4[4];
    deriv(s0, k1);
    const State s1{s0.r + h * 0.5f * k1[0], s0.vr + h * 0.5f * k1[1],
                   s0.vt + h * 0.5f * k1[2], s0.theta + h * 0.5f * k1[3]};
    deriv(s1, k2);
    const State s2{s0.r + h * 0.5f * k2[0], s0.vr + h * 0.5f * k2[1],
                   s0.vt + h * 0.5f * k2[2], s0.theta + h * 0.5f * k2[3]};
    deriv(s2, k3);
    const State s3{s0.r + h * k3[0], s0.vr + h * k3[1], s0.vt + h * k3[2], s0.theta + h * k3[3]};
    deriv(s3, k4);
    r_ = s0.r + h / 6.0f * (k1[0] + 2.0f * k2[0] + 2.0f * k3[0] + k4[0]);
    vr_ = s0.vr + h / 6.0f * (k1[1] + 2.0f * k2[1] + 2.0f * k3[1] + k4[1]);
    vt_ = s0.vt + h / 6.0f * (k1[2] + 2.0f * k2[2] + 2.0f * k3[2] + k4[2]);
    theta_ = s0.theta + h / 6.0f * (k1[3] + 2.0f * k2[3] + 2.0f * k3[3] + k4[3]);
    return r_ - PLANET_RADIUS >= ORBIT_MIN_SAFE_ALTITUDE;
}

void OrbitPodController::update(float dt) {
    if (!scene_ || !engineScene_ || !podRoot_) return;
    dt = std::min(std::max(dt, 0.0f), 0.1f);

    if (!active_) {
        idleTime_ += dt;
        earthPhase_ -= orbit::EARTH_SPIN_RATE * dt;
        if (earthSpin_) earthSpin_->rotation.y = orbit::EARTH_SPIN_START + earthPhase_;
        podRoot_->hasQuaternion = false;
        podRoot_->position = {0.0f, altitude(), 0.0f};
        podRoot_->rotation = {orbit::POD_PITCH_START,
                              orbit::POD_YAW_START + idleTime_ * orbit::POD_YAW_RATE,
                              orbit::POD_ROLL_START +
                                  std::sin(idleTime_ * orbit::POD_IDLE_ROLL_RATE) * orbit::POD_IDLE_ROLL_AMPLITUDE};
        if (flame_) flame_->visible = false;
        if (engineLightIndex_ >= 0 && engineLightIndex_ < int(engineScene_->pointLights.size())) {
            engineScene_->pointLights[size_t(engineLightIndex_)].intensity = 0.0f;
        }
        burnLevel_ = 0.0f;
        return;
    }

    if (controls_.throttleUp) throttle_ = clampf(throttle_ + ORBIT_THROTTLE_RATE * dt, 0.0f, 1.0f);
    if (controls_.throttleDown) throttle_ = clampf(throttle_ - ORBIT_THROTTLE_RATE * dt, 0.0f, 1.0f);
    updateAttitude(dt);

    const bool translating = rcsOn_ && (std::fabs(controls_.forward) + std::fabs(controls_.right) +
                                        std::fabs(controls_.up)) > 0.01f;
    const bool burningNow = engineOn_ && throttle_ > 0.002f && propellant_ > 0.0f;
    if (burningNow || translating) warpIndex_ = 0;

    const float simDt = dt * timeWarp();
    const int steps = std::max(1, int(std::ceil(simDt / 0.5f)));
    const float h = simDt / float(steps);
    bool reboosted = false;
    bool emptied = false;

    for (int i = 0; i < steps; i++) {
        float engineAccel = 0.0f;
        if (engineOn_ && throttle_ > 0.002f && propellant_ > 0.0f) {
            const float massNow = dryMass_ + propellant_;
            const float thrust = ORBIT_ENGINE_THRUST * throttle_;
            engineAccel = thrust / std::max(massNow, 1.0f);
            const float mdot = thrust / (ORBIT_ENGINE_ISP * ORBIT_G0);
            const float burn = std::min(propellant_, mdot * h);
            propellant_ = std::max(0.0f, propellant_ - burn);
            if (propellant_ <= 0.0f) emptied = true;
        }
        const Vec3 nose = quatRotate(q_, Vec3{0.0f, 1.0f, 0.0f});
        float radialAccel = engineAccel * nose.y;
        float tangentialAccel = engineAccel * nose.x;
        if (rcsOn_) {
            Vec3 dir{controls_.right, controls_.forward, controls_.up};
            const float len = v3Len(dir);
            if (len > 0.01f) {
                dir = v3Scale(dir, 1.0f / len);
                const Vec3 worldDir = quatRotate(q_, dir);
                radialAccel += ORBIT_RCS_ACCEL * worldDir.y;
                tangentialAccel += ORBIT_RCS_ACCEL * worldDir.x;
            }
        }
        const float oldTheta = theta_;
        const bool safe = integrateOrbit(h, radialAccel, tangentialAccel);
        earthPhase_ -= (theta_ - oldTheta);
        theta_ = std::fmod(theta_, TAU);
        missionTime_ += h;
        if (!safe) {
            resetOrbitState();
            emit("reentry", "ORBIT DECAY", "Autopilot reboost \xC2\xB7 circular 40 km orbit restored");
            reboosted = true;
            break;
        }
    }

    if (!reboosted) {
        if (engineOn_ && (propellant_ <= 0.0f || emptied)) {
            propellant_ = 0.0f;
            engineOn_ = false;
            emit("warn", "PROPELLANT DEPLETED", "Main engine cutoff \xC2\xB7 reset the orbit to refuel");
        }
        if (!lowPropellantWarned_ && propellantFraction() > 0.0f && propellantFraction() <= 0.15f) {
            lowPropellantWarned_ = true;
            emit("warn", "LOW PROPELLANT", "Main engine propellant below 15%");
        }
    }

    updateVisuals(dt);
}

void OrbitPodController::updateVisuals(float dt) {
    if (!podRoot_) return;
    podRoot_->setQuaternion(q_);
    podRoot_->position = {0.0f, altitude(), 0.0f};
    if (earthSpin_) earthSpin_->rotation.y = orbit::EARTH_SPIN_START + earthPhase_;

    const float target = (active_ && engineOn_ && throttle_ > 0.002f && propellant_ > 0.0f) ? throttle_ : 0.0f;
    burnLevel_ += (target - burnLevel_) * (1.0f - std::exp(-7.0f * dt));
    if (std::fabs(target - burnLevel_) < 0.001f) burnLevel_ = target;

    if (flame_) {
        const float level = clampf(burnLevel_, 0.0f, 1.0f);
        flame_->visible = active_ && engineOn_ && propellant_ > 0.0f && level > 0.015f;
        const float radialScale = 0.82f + 0.18f * level;
        flame_->scale = {radialScale, 0.30f + 0.70f * level, radialScale};
    }
    if (engineScene_ && engineLightIndex_ >= 0 && engineLightIndex_ < int(engineScene_->pointLights.size())) {
        PointLight& light = engineScene_->pointLights[size_t(engineLightIndex_)];
        const Vec3 nozzle = quatRotate(q_, Vec3{0.0f, -4.0f, 0.0f});
        light.position = {nozzle.x, altitude() + nozzle.y, nozzle.z};
        light.intensity = active_ ? 28.0f * clampf(burnLevel_, 0.0f, 1.0f) : 0.0f;
    }
}

} // namespace game
