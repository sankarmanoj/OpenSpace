// Long Ascent — manual launch flight controller and navball renderer (C++ port).
//
// Ported from the original JavaScript flight controller (archived under docs/).
// Game-level flight code: stage masses, thrust, fuel, gravity, drag, attitude
// control, SAS modes, boosters/core separation, smoke and the flight HUD's
// attitude source. The Pookoo engine supplies the scene, materials, particles
// and quaternion math.

#include "game/flight/flight.hpp"

#include "game/objects/nerid_planet/nerid_planet.hpp"
#include "game/scenes/meridian/meridian_scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace game {

// CPU height field built by the Meridian scene implementation. The new scene
// contract does not expose it in a header yet, so declare what flight needs.
float terrainHeight(float x, float z);

namespace {

constexpr float G0 = 9.80665f;
constexpr float EARTH_RADIUS = PLANET_RADIUS;
constexpr float DRAG_AREA = 26.0f;
constexpr float SAS_MAX_RATE = 0.85f;
constexpr float SAS_GAIN = 2.1f;
constexpr float PITCH_ACCEL = 0.42f;
constexpr float YAW_ACCEL = 0.42f;
constexpr float ROLL_ACCEL = 0.95f;
constexpr float PITCH_RATE = 0.52f;
constexpr float YAW_RATE = 0.52f;
constexpr float ROLL_RATE = 0.95f;
constexpr float MANUAL_DAMPING = 0.95f;
constexpr float SAS_RESPONSE = 5.0f;
constexpr float THROTTLE_RATE = 0.72f;

constexpr float SPACE_FOG_COLOR[3] = {0.006f, 0.008f, 0.018f};
// Blue high-altitude aerial haze used while the local complex hands off to the
// scaled-space planet. The scene fog's height falloff keeps this off the rocket
// (it is high above the ground) while fading the local terrain and sea away.
constexpr float HIGH_FOG_COLOR[3] = {0.17f, 0.29f, 0.48f};
constexpr float HANDOFF_FOG_DENSITY = 0.0055f;

const char* const kSasLabels[] = {
    "STABILITY",
    "PROGRADE",
    "RETROGRADE",
    "RADIAL OUT",
    "RADIAL IN",
};

struct StagePlanEntry {
    const char* id;
    const char* label;
    const char* shortName;
    const char* hint;
};

const StagePlanEntry kStagePlan[] = {
    {"ignition", "IGNITION / LIFTOFF", "IGNITION", "SPACE \xC2\xB7 IGNITE"},
    {"boosters", "BOOSTER SEPARATION", "BOOSTER SEP", "SPACE \xC2\xB7 STAGE"},
    {"core", "CORE SEPARATION", "CORE SEP", "SPACE \xC2\xB7 STAGE"},
};
constexpr int kStagePlanCount = int(sizeof(kStagePlan) / sizeof(kStagePlan[0]));

// The launch flight uses the same compression ladder as the orbit controller.
// Warp is deliberately tied to coasting: a lit main engine always returns the
// flight to real time so a burn cannot be skipped.
constexpr float FLIGHT_WARP_STEPS[] = {1.0f, 5.0f, 20.0f, 100.0f};
constexpr int FLIGHT_WARP_COUNT = int(sizeof(FLIGHT_WARP_STEPS) / sizeof(FLIGHT_WARP_STEPS[0]));

// Deterministic pseudo-random helper, matching JS `rand(i, salt)` exactly
// (double-precision sin/fract then rounded to float when stored).
float rand01(int i, int salt) {
    const double x = std::sin(double(i) * 127.1 + double(salt) * 311.7) * 43758.5453;
    return float(x - std::floor(x));
}

// q_dot = 0.5 * q * [omega, 0]
Quat rotateByBodyOmega(const Quat& q, const Vec3& omega, float h) {
    const float half = h * 0.5f;
    const Quat dq = quatMultiply(q, Quat{omega.x * half, omega.y * half, omega.z * half, 0.0f});
    return quatNormalize(Quat{q.x + dq.x, q.y + dq.y, q.z + dq.z, q.w + dq.w});
}

std::string formatThousands(long long value) {
    const bool neg = value < 0;
    std::string digits = std::to_string(neg ? -value : value);
    std::string out;
    out.reserve(digits.size() + digits.size() / 3);
    for (size_t i = 0; i < digits.size(); i++) {
        if (i > 0 && (digits.size() - i) % 3 == 0) out.push_back(',');
        out.push_back(digits[i]);
    }
    return neg ? "-" + out : out;
}

} // namespace

// ---------------------------------------------------------------------------
// RocketFlight
// ---------------------------------------------------------------------------

RocketFlight::RocketFlight(MeridianScene& scene, FlightEventCallback onEvent)
    : owner_(&scene), onEvent_(std::move(onEvent)) {
    scene_ = &scene.scene();
    rocket_ = scene.rocket().handles();
    environmentRoot_ = scene.environmentRoot();
    planet_ = &scene.planet();
    if (!rocket_.root) {
        throw std::runtime_error("Rocket flight requires a built Meridian rocket");
    }

    smoke_ = nullptr;
    for (FxSystem* s : scene_->fx) {
        if (s && s->name == "flight-smoke") {
            smoke_ = s;
            break;
        }
    }
    if (smoke_) configureSmoke();

    // Pad bounce light is reused as the engine plume light while in flight.
    light_ = nullptr;
    for (PointLight& l : scene_->pointLights) {
        if (l.name == "pad-bounce") {
            light_ = &l;
            break;
        }
    }

    skyIntensity_ = scene_->sky.skyIntensity;
    cloudCoverage_ = scene_->sky.cloudCoverage;
    cloudDensity_ = scene_->sky.cloudDensity;
    cirrus_ = scene_->sky.cirrus;
    starIntensity_ = scene_->sky.starIntensity;
    fogColor_ = scene_->fog.color;
    fogDensity_ = scene_->fog.density;
    cameraFar_ = scene_->camera.far;
    if (light_) {
        originalLight_ = *light_;
        hasOriginalLight_ = true;
    }

    // Side boosters.
    boosters_.nodes = rocket_.boosters.nodes;
    boosters_.flames = rocket_.boosters.flames;
    boosters_.exits = rocket_.boosters.exits;
    makePart(boosters_, "boosters", "BOOSTERS", 44000.0f, 250000.0f, 4000000.0f, 265.0f,
             rocket_.boosters.refY);

    // Core stage.
    if (rocket_.core.node) core_.nodes.push_back(rocket_.core.node);
    if (rocket_.core.flame) core_.flames.push_back(rocket_.core.flame);
    core_.exits.push_back(rocket_.core.exit);
    makePart(core_, "core", "CORE", 38000.0f, 260000.0f, 6400000.0f, 320.0f, rocket_.core.refY);

    // Upper stage.
    if (rocket_.upper.node) upper_.nodes.push_back(rocket_.upper.node);
    if (rocket_.upper.flame) upper_.flames.push_back(rocket_.upper.flame);
    upper_.exits.push_back(rocket_.upper.exit);
    makePart(upper_, "upper", "UPPER", 24000.0f, 85000.0f, 1100000.0f, 380.0f, rocket_.upper.refY);

    reset();
}

void RocketFlight::makePart(Part& part, const std::string& key, const std::string& label,
                            float dry, float prop, float thrust, float isp, float refY) {
    part.key = key;
    part.dry = dry;
    part.prop = prop;
    part.propMax = prop;
    part.thrust = thrust;
    part.isp = isp;
    part.label = label;
    part.refY = refY;
    part.attached = true;
    part.active = false;
    part.spool = 0.0f;
    part.homes.clear();
    part.homes.reserve(part.nodes.size());
    for (Node* node : part.nodes) part.homes.push_back(node ? node->position : Vec3{});
}

void RocketFlight::configureSmoke() {
    if (!smoke_ || smoke_->instances.empty()) return;
    std::vector<float>& a = smoke_->instances;
    const int padCount = smoke_->padCount;
    const int n = smoke_->count;
    for (int i = 0; i < n; i++) {
        const size_t o = size_t(i) * 18;
        if (o + 17 >= a.size()) break;
        const bool pad = i < padCount;
        a[o + 6] = rand01(i, 1);                                             // phase
        a[o + 7] = pad ? 6.8f + rand01(i, 2) * 4.6f : 2.1f + rand01(i, 2) * 2.6f; // lifetime
        a[o + 8] = pad ? 3.2f + rand01(i, 3) * 2.8f : 0.7f + rand01(i, 3) * 0.7f; // start size
        a[o + 9] = pad ? 17.0f + rand01(i, 4) * 12.0f : 5.0f + rand01(i, 4) * 5.5f; // end size
        a[o + 10] = 0.0f;
        a[o + 11] = (rand01(i, 5) - 0.5f) * (pad ? 0.14f : 0.42f);            // spin
        a[o + 12] = rand01(i, 6);                                            // seed
        a[o + 13] = pad ? 0.85f + rand01(i, 7) * 0.35f : 0.78f + rand01(i, 7) * 0.42f;
        a[o + 14] = 1.0f;
        a[o + 15] = 0.965f;
        a[o + 16] = 0.92f;
        a[o + 17] = pad ? 0.75f + rand01(i, 8) * 1.4f : 0.55f + rand01(i, 8) * 1.65f;
    }
}

void RocketFlight::clearSmoke() {
    if (!smoke_ || smoke_->instances.empty()) return;
    std::vector<float>& a = smoke_->instances;
    const int n = smoke_->count;
    for (int i = 0; i < n; i++) {
        const size_t o = size_t(i) * 18 + 10;
        if (o >= a.size()) break;
        a[o] = 0.0f;
    }
}

void RocketFlight::reset() {
    Scene* scene = scene_;
    Sky& sky = scene->sky;
    Fog& fog = scene->fog;
    sky.skyIntensity = skyIntensity_;
    sky.cloudCoverage = cloudCoverage_;
    sky.cloudDensity = cloudDensity_;
    sky.cirrus = cirrus_;
    sky.starIntensity = starIntensity_;
    fog.color = fogColor_;
    fog.density = fogDensity_;
    if (light_ && hasOriginalLight_) *light_ = originalLight_;
    if (environmentRoot_) environmentRoot_->visible = true;
    if (planet_) {
        planet_->visible = false;
        if (Mesh* atmosphere = planet_->atmosphere()) {
            atmosphere->visible = !planet_->usesSatelliteMaps();
        }
    }
    scene->camera.far = cameraFar_;
    planetView_ = false;
    planetBlend_ = 0.0f;

    // Put every stage back on the rocket at its pad pose.
    Node* root = rocket_.root;
    Part* parts[3] = {&boosters_, &core_, &upper_};
    for (Part* pp : parts) {
        Part& part = *pp;
        part.attached = true;
        part.active = false;
        part.prop = part.propMax;
        part.spool = 0.0f;
        for (size_t i = 0; i < part.nodes.size(); i++) {
            Node* node = part.nodes[i];
            if (!node) continue;
            if (node->parent && node->parent != root) node->parent->remove(node);
            if (node->parent != root) root->add(node);
            node->visible = true;
            if (i >= part.homes.size()) {
                // Defensive: never expected for a built scene.
                node->position = {0, 0, 0};
            } else {
                node->position = part.homes[i];
            }
            node->quaternion = quatIdentity();
            node->hasQuaternion = false;
            node->rotation = {0, 0, 0};
            node->scale = {1, 1, 1};
        }
        for (Node* flame : part.flames) setFlame(flame, false);
    }
    root->visible = true;
    root->position = {0, ROCKET_BASE, 0};
    root->quaternion = quatIdentity();
    root->hasQuaternion = false;
    root->rotation = {0, 0, 0};
    root->scale = {1, 1, 1};

    q = quatIdentity();
    omega_ = {0, 0, 0};
    vel = {0, 0, 0};
    comY_ = computeComY();
    pos = {0, ROCKET_BASE + comY_, 0};
    altZero_ = ROCKET_BASE + comY_;
    altitude = 0.0f;

    active = false;
    armed = false;
    launched = false;
    crashed = false;
    spaceReached = false;
    stageIndex_ = 0;
    throttle = 1.0f;
    sasOn = false;
    sasMode = 0;
    rcsOn = false;
    missionTime = 0.0f;
    sceneTime_ = scene->time;
    hasLaunchSceneTime_ = false;
    launchSceneTime_ = 0.0f;
    hasPadClearTime_ = false;
    padClearTime_ = 0.0f;
    maxQPeak_ = 0.0f;
    maxQ_ = 0.0f;
    maxAltitude_ = 0.0f;
    maxSpeed_ = 0.0f;
    warpIndex_ = 0;
    planetView_ = false;
    planetBlend_ = 0.0f;
    flags_ = Flags{};
    history_.clear();
    debris_.clear();
    controls_ = Controls{};
    clearSmoke();
}

void RocketFlight::begin() {
    reset();
    active = true;
    armed = true;
}

// ---------------------------------------------------------------------------
// Staging and lifecycle
// ---------------------------------------------------------------------------

void RocketFlight::ignite() {
    if (launched) return;
    warpIndex_ = 0;
    launched = true;
    launchSceneTime_ = scene_->time;
    hasLaunchSceneTime_ = true;
    stageIndex_ = 1;
    boosters_.active = true;
    core_.active = true;
    upper_.active = false;
    emit("ignition", "MAIN ENGINE START", "Nine engines lit \xC2\xB7 hold-down clamps released.");
}

bool RocketFlight::stage() {
    if (!armed || crashed) return false;
    if (!launched) {
        ignite();
        return true;
    }
    if (stageIndex_ == 1) {
        jettisonBoosters();
        stageIndex_ = 2;
        return true;
    }
    if (stageIndex_ == 2) {
        jettisonCore();
        stageIndex_ = 3;
        return true;
    }
    return false;
}

void RocketFlight::jettisonBoosters() {
    for (size_t i = 0; i < boosters_.nodes.size(); i++) {
        Node* node = boosters_.nodes[i];
        if (!node) continue;
        const float side = node->position.x >= 0.0f ? 1.0f : -1.0f;
        const Vec3 kick{side * 5.0f, 0.2f, -0.4f};
        const Vec3 exit = i < boosters_.exits.size() ? boosters_.exits[i] : Vec3{};
        detachNode(node, exit, kick, side * 0.16f, 0.05f);
    }
    setPartDetached(boosters_);
    emit("boosters", "BOOSTER SEPARATION", "Both side boosters jettisoned.");
}

void RocketFlight::jettisonCore() {
    Node* node = core_.nodes.empty() ? nullptr : core_.nodes[0];
    if (node) detachNode(node, rocket_.core.exit, Vec3{0.0f, -2.5f, -1.0f}, 0.08f, -0.10f);
    setPartDetached(core_);
    upper_.active = true;
    emit("core", "CORE SEPARATION", "Core stage jettisoned \xC2\xB7 upper-stage engine start.");
}

void RocketFlight::setPartDetached(Part& part) {
    part.attached = false;
    part.active = false;
    part.spool = 0.0f;
    for (Node* flame : part.flames) setFlame(flame, false);
    updateComReference();
}

void RocketFlight::updateComReference() {
    const float oldCom = comY_;
    const float newCom = computeComY();
    if (!std::isfinite(newCom) || std::fabs(newCom - oldCom) < 1e-6f) {
        comY_ = newCom;
        return;
    }
    const Vec3 shift = quatRotate(q, Vec3{0.0f, newCom - oldCom, 0.0f});
    pos = v3Add(pos, shift);
    altZero_ += shift.y;
    comY_ = newCom;
}

void RocketFlight::detachNode(Node* node, const Vec3& exit, const Vec3& kick, float spinScale,
                              float spinY) {
    (void)exit; // exitPoints are unused by the reference implementation
    if (!node || !rocket_.root) return;
    const Quat qq = q;
    const float oldCom = comY_;
    const Vec3 worldPos = v3Add(rocket_.root->position, quatRotate(qq, node->position));
    const Vec3 omegaWorld = quatRotate(qq, omega_);
    const Vec3 rel = quatRotate(qq, v3Sub(node->position, Vec3{0.0f, oldCom, 0.0f}));
    Vec3 vel = v3Add(vel, v3Cross(omegaWorld, rel));
    vel = v3Add(vel, quatRotate(qq, kick));
    node->position = worldPos;
    node->setQuaternion(qq);
    node->rotation = {0, 0, 0};
    scene_->root.add(node);
    const float seed = worldPos.y + worldPos.z * 0.37f;
    const Vec3 spin{std::sin(seed) * spinScale,
                    spinY + std::sin(seed * 0.7f) * spinScale,
                    std::cos(seed * 1.3f) * spinScale};
    debris_.push_back(Debris{node, worldPos, vel, qq, spin});
}

// ---------------------------------------------------------------------------
// Inputs
// ---------------------------------------------------------------------------

void RocketFlight::setThrottle(float value) {
    throttle = clampf(value, 0.0f, 1.0f);
    // Opening the throttle while coasting at warp ends the compression at once;
    // the burn itself always runs in real time.
    if (launched && throttle > 0.002f && currentThrust() > 1.0f) warpIndex_ = 0;
}

void RocketFlight::setThrottleInput(bool up, bool down) {
    controls_.throttleUp = up;
    controls_.throttleDown = down;
}

void RocketFlight::setAttitudeInput(float pitch, float yaw, float roll) {
    controls_.pitch = clampf(pitch, -1.0f, 1.0f);
    controls_.yaw = clampf(yaw, -1.0f, 1.0f);
    controls_.roll = clampf(roll, -1.0f, 1.0f);
}

void RocketFlight::toggleSas() { sasOn = !sasOn; }

void RocketFlight::cycleSasMode() {
    sasMode = (sasMode + 1) % 5;
    sasOn = true;
    emit("sas", std::string("SAS \xC2\xB7 ") + kSasLabels[sasMode], "");
}

void RocketFlight::toggleRcs() { rcsOn = !rcsOn; }

float RocketFlight::timeWarp() const {
    if (warpIndex_ < 0) return FLIGHT_WARP_STEPS[0];
    if (warpIndex_ >= FLIGHT_WARP_COUNT) return FLIGHT_WARP_STEPS[FLIGHT_WARP_COUNT - 1];
    return FLIGHT_WARP_STEPS[warpIndex_];
}

bool RocketFlight::timeWarpBlocked() const {
    return launched && !crashed && currentThrust() > 1.0f && throttle > 0.002f;
}

void RocketFlight::stepTimeWarp(int direction) {
    if (!armed || direction == 0) return;
    if (!launched || crashed) {
        emit("warp", "WARP UNAVAILABLE", "Lift off before accelerating flight time");
        return;
    }
    if (direction > 0 && timeWarpBlocked()) {
        emit("warp", "CUT ENGINE TO WARP",
             "Main engine must be off before accelerating flight time");
        return;
    }
    const int next = std::max(0, std::min(FLIGHT_WARP_COUNT - 1,
                                          warpIndex_ + (direction > 0 ? 1 : -1)));
    if (next == warpIndex_) return;
    warpIndex_ = next;
    const int warp = int(std::floor(timeWarp() + 0.5f));
    emit("warp", "TIME WARP \xC3\x97" + std::to_string(warp),
         "Flight time acceleration \xC2\xB7 physics keeps its fixed step");
}

void RocketFlight::emit(const std::string& type, const std::string& title,
                        const std::string& detail) {
    if (onEvent_) onEvent_(FlightEvent{type, title, detail});
}

void RocketFlight::consumeContinuousControls(float dt) {
    if (controls_.throttleUp) throttle = clampf(throttle + THROTTLE_RATE * dt, 0.0f, 1.0f);
    if (controls_.throttleDown) throttle = clampf(throttle - THROTTLE_RATE * dt, 0.0f, 1.0f);
    if (launched && throttle > 0.002f && currentThrust() > 1.0f) warpIndex_ = 0;
}

// ---------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------

void RocketFlight::update(float dt, float time) {
    if (!armed) return;
    sceneTime_ = time;
    consumeContinuousControls(dt);

    if (!launched) {
        updateFlames(dt);
        updateSmoke(time);
        return;
    }

    // Time warp compresses flight time only. Controls and the visual effects
    // cadence stay in real time; the physics runs the same 120 Hz fixed step
    // no matter how much simulation time this frame carries.
    if (timeWarpBlocked()) warpIndex_ = 0;
    const float simDt = std::max(0.0f, dt) * timeWarp();
    float remaining = simDt;
    int guard = 0;
    const int maxSteps = int(std::ceil(simDt * 120.0f)) + 4;
    const bool wasSpaceReached = spaceReached;
    while (remaining > 1e-5f && guard++ < maxSteps) {
        const float h = std::min(remaining, 1.0f / 120.0f);
        if (!crashed) {
            step(h);
            missionTime += h;
            maxAltitude_ = std::max(maxAltitude_, altitude);
            maxSpeed_ = std::max(maxSpeed_, v3Len(vel));
            // Collision and event checks run at the simulation step so a
            // high warp cannot tunnel through the ground or overshoot the
            // space line before the result pauses the flight.
            updateRootTransform();
            checkCollision();
            if (!crashed) checkEvents();
        }
        remaining -= h;
        if (crashed || (!wasSpaceReached && spaceReached)) break;
    }

    updateRootTransform();
    updateDebris(dt);
    updateFlames(dt);
    updateEngineLight();
    applyEnvironment();
    pushHistory(time);
    updateSmoke(time);
}

void RocketFlight::step(float h) {
    updateAttitude(h);
    comY_ = computeComY();

    const Vec3 nose = quatRotate(q, Vec3{0.0f, 1.0f, 0.0f});
    const float alt = altitude;
    const float mass = currentMass();
    float thrust = 0.0f;
    Part* parts[3] = {&boosters_, &core_, &upper_};
    for (Part* pp : parts) {
        Part& part = *pp;
        if (!part.attached || !part.active || part.prop <= 0.0f) continue;
        const float want = part.thrust * throttle;
        const float available = part.prop / std::max(h, 1e-5f) * part.isp * G0;
        const float actual = std::min(want, available);
        part.prop = std::max(0.0f, part.prop - actual / (part.isp * G0) * h);
        thrust += actual;
    }

    const float grav = G0 * std::pow(EARTH_RADIUS / (EARTH_RADIUS + std::max(0.0f, alt)), 2.0f);
    const float speed = v3Len(vel);
    Vec3 accel{0.0f, -grav, 0.0f};
    if (mass > 1.0f) {
        accel.x += nose.x * thrust / mass;
        accel.y += nose.y * thrust / mass;
        accel.z += nose.z * thrust / mass;
        if (speed > 0.01f) {
            const float rho = 1.225f * std::exp(-std::max(0.0f, alt) / 8500.0f);
            const float dr = 0.5f * rho * speed * speed * DRAG_AREA / mass;
            accel.x -= vel.x / speed * dr;
            accel.y -= vel.y / speed * dr;
            accel.z -= vel.z / speed * dr;
            maxQPeak_ = std::max(maxQPeak_, 0.5f * rho * speed * speed);
        }
    }

    vel = Vec3{vel.x + accel.x * h, vel.y + accel.y * h, vel.z + accel.z * h};
    pos = Vec3{pos.x + vel.x * h, pos.y + vel.y * h, pos.z + vel.z * h};
    comY_ = computeComY();
    altitude = pos.y - altZero_;
}

void RocketFlight::updateAttitude(float h) {
    const float auth = rcsOn ? 1.25f : 1.0f;

    if (!sasOn) {
        const float tx = controls_.pitch * PITCH_ACCEL * auth;
        const float tz = -controls_.yaw * YAW_ACCEL * auth;
        const float ty = controls_.roll * ROLL_ACCEL * auth;
        const float d = std::exp(-MANUAL_DAMPING * h);
        omega_ = Vec3{omega_.x * d + tx * (1.0f - d) / MANUAL_DAMPING,
                      omega_.y * d + ty * (1.0f - d) / MANUAL_DAMPING,
                      omega_.z * d + tz * (1.0f - d) / MANUAL_DAMPING};
    } else if (sasMode == 0) {
        const Vec3 target{controls_.pitch * PITCH_RATE, controls_.roll * ROLL_RATE,
                          -controls_.yaw * YAW_RATE};
        const float k = 1.0f - std::exp(-SAS_RESPONSE * auth * h);
        omega_ = Vec3{lerpf(omega_.x, target.x, k), lerpf(omega_.y, target.y, k),
                      lerpf(omega_.z, target.z, k)};
    } else {
        Vec3 target;
        if (!sasTarget(&target)) {
            const float k = 1.0f - std::exp(-SAS_RESPONSE * 0.6f * h);
            omega_ = Vec3{lerpf(omega_.x, 0.0f, k), lerpf(omega_.y, 0.0f, k),
                          lerpf(omega_.z, 0.0f, k)};
        } else {
            const Vec3 nose = quatRotate(q, Vec3{0.0f, 1.0f, 0.0f});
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
            Vec3 desired = quatRotate(quatConjugate(q), rotWorld);
            desired = v3Scale(desired, SAS_GAIN);
            const float mag = v3Len(desired);
            if (mag > SAS_MAX_RATE) desired = v3Scale(desired, SAS_MAX_RATE / mag);
            desired.y = 0.0f; // do not command roll in directional SAS modes
            const float k = 1.0f - std::exp(-SAS_RESPONSE * auth * h);
            omega_ = Vec3{lerpf(omega_.x, desired.x, k), lerpf(omega_.y, desired.y * 0.4f, k),
                          lerpf(omega_.z, desired.z, k)};
        }
    }

    q = rotateByBodyOmega(q, omega_, h);
}

bool RocketFlight::sasTarget(Vec3* out) const {
    const float speed = v3Len(vel);
    if (sasMode == 1) {
        if (speed > 5.0f) {
            if (out) *out = v3Scale(vel, 1.0f / speed);
            return true;
        }
        return false;
    }
    if (sasMode == 2) {
        if (speed > 5.0f) {
            if (out) *out = v3Scale(vel, -1.0f / speed);
            return true;
        }
        return false;
    }
    if (sasMode == 3) {
        if (out) *out = Vec3{0.0f, 1.0f, 0.0f};
        return true;
    }
    if (sasMode == 4) {
        if (out) *out = Vec3{0.0f, -1.0f, 0.0f};
        return true;
    }
    return false;
}

float RocketFlight::computeComY() const {
    float m = 0.0f;
    float y = 0.0f;
    const Part* parts[3] = {&boosters_, &core_, &upper_};
    for (const Part* pp : parts) {
        const Part& part = *pp;
        if (!part.attached) continue;
        const float mass = part.dry + part.prop;
        m += mass;
        y += mass * part.refY;
    }
    return m > 0.0f ? y / m : 0.0f;
}

float RocketFlight::currentMass() const {
    float m = 0.0f;
    const Part* parts[3] = {&boosters_, &core_, &upper_};
    for (const Part* pp : parts) {
        const Part& part = *pp;
        if (part.attached) m += part.dry + part.prop;
    }
    return m;
}

float RocketFlight::currentThrust() const {
    float t = 0.0f;
    const Part* parts[3] = {&boosters_, &core_, &upper_};
    for (const Part* pp : parts) {
        const Part& part = *pp;
        if (part.attached && part.active && part.prop > 0.0f) t += part.thrust * throttle;
    }
    return t;
}

void RocketFlight::updateRootTransform() {
    const Vec3 c = quatRotate(q, Vec3{0.0f, comY_, 0.0f});
    rocket_.root->position = Vec3{pos.x - c.x, pos.y - c.y, pos.z - c.z};
    rocket_.root->setQuaternion(q);
}

bool RocketFlight::primaryExit(Vec3* out) const {
    if (core_.attached && core_.active && core_.prop > 0.0f) {
        if (out) *out = rocket_.core.exit;
        return true;
    }
    if (upper_.attached && upper_.active && upper_.prop > 0.0f) {
        if (out) *out = rocket_.upper.exit;
        return true;
    }
    return false;
}

bool RocketFlight::engineWorldPosition(Vec3* out) const {
    Vec3 exit;
    if (!primaryExit(&exit)) return false;
    if (out) *out = v3Add(rocket_.root->position, quatRotate(q, exit));
    return true;
}

void RocketFlight::pushHistory(float time) {
    Vec3 engine;
    const bool hasEngine = engineWorldPosition(&engine);
    const bool firing = hasEngine && throttle > 0.005f;
    HistoryPoint point;
    point.t = time;
    point.pos = hasEngine ? engine : Vec3{};
    point.hasPos = hasEngine;
    point.firing = firing;
    history_.push_back(point);
    const float cutoff = time - 9.0f;
    while (history_.size() > 2 && history_.front().t < cutoff) history_.erase(history_.begin());
}

bool RocketFlight::sampleHistory(float time, Vec3* pos, bool* firing) const {
    const std::vector<HistoryPoint>& h = history_;
    if (h.empty()) return false;
    if (time < h.front().t - 0.05f || time > h.back().t + 0.05f) return false;
    if (time <= h.front().t) {
        if (pos) *pos = h.front().pos;
        if (firing) *firing = h.front().firing;
        return true;
    }
    if (time >= h.back().t) {
        if (pos) *pos = h.back().pos;
        if (firing) *firing = h.back().firing;
        return true;
    }
    size_t lo = 0;
    size_t hi = h.size() - 1;
    while (hi - lo > 1) {
        const size_t mid = (lo + hi) >> 1;
        if (h[mid].t <= time)
            lo = mid;
        else
            hi = mid;
    }
    const HistoryPoint& a = h[lo];
    const HistoryPoint& b = h[hi];
    const float f = (time - a.t) / std::max(1e-6f, b.t - a.t);
    if (!a.hasPos || !b.hasPos) {
        if (pos) *pos = a.hasPos ? a.pos : b.pos;
        if (firing) *firing = false;
        return true;
    }
    if (pos) *pos = v3Lerp(a.pos, b.pos, f);
    if (firing) *firing = a.firing && b.firing;
    return true;
}

void RocketFlight::updateSmoke(float time) {
    if (!smoke_ || smoke_->instances.empty()) return;
    std::vector<float>& a = smoke_->instances;
    const int padCount = smoke_->padCount;
    const float spaceFade =
        1.0f - smoothstepf(24000.0f, 90000.0f, std::max(0.0f, altitude)) * 0.88f;
    if (!launched) {
        clearSmoke();
        return;
    }
    const int n = smoke_->count;
    for (int i = 0; i < n; i++) {
        const size_t o = size_t(i) * 18;
        if (o + 17 >= a.size()) break;
        const float phase = a[o + 6];
        const float life = a[o + 7];
        const float age = std::fmod(time / std::max(life, 0.1f) + phase, 1.0f) * life;
        const float spawnT = time - age;
        const bool pad = i < padCount;
        if (pad) {
            const bool activePad = !hasPadClearTime_ || spawnT < padClearTime_;
            a[o + 10] = activePad ? (0.16f + rand01(i, 9) * 0.18f) : 0.0f;
            if (!activePad) continue;
            const float ang = rand01(i, 10) * PI * 2.0f;
            const float radius = 3.2f + rand01(i, 11) * 9.0f;
            a[o + 0] = std::cos(ang) * radius;
            a[o + 1] = 9.0f + rand01(i, 12) * 7.0f;
            a[o + 2] = std::sin(ang) * radius;
            const float outv = 2.0f + rand01(i, 13) * 4.5f;
            a[o + 3] = std::cos(ang) * outv;
            a[o + 4] = 2.2f + rand01(i, 14) * 4.2f;
            a[o + 5] = std::sin(ang) * outv;
        } else {
            if (hasLaunchSceneTime_ && spawnT < launchSceneTime_) {
                a[o + 10] = 0.0f;
                continue;
            }
            Vec3 spos;
            bool firing = false;
            if (!sampleHistory(spawnT, &spos, &firing) || !firing) {
                a[o + 10] = 0.0f;
                continue;
            }
            a[o + 10] = (0.20f + rand01(i, 9) * 0.22f) * (0.35f + 0.65f * spaceFade);
            a[o + 0] = spos.x + (rand01(i, 10) - 0.5f) * 1.2f;
            a[o + 1] = spos.y + (rand01(i, 11) - 0.5f) * 0.9f;
            a[o + 2] = spos.z + (rand01(i, 12) - 0.5f) * 1.2f;
            a[o + 3] = (rand01(i, 13) - 0.5f) * 3.0f;
            a[o + 4] = -1.0f + rand01(i, 14) * 2.4f;
            a[o + 5] = (rand01(i, 15) - 0.5f) * 3.0f;
        }
    }
}

void RocketFlight::updateFlames(float dt) {
    Part* parts[3] = {&boosters_, &core_, &upper_};
    for (Part* pp : parts) {
        Part& part = *pp;
        const float target = (part.attached && part.active && part.prop > 0.0f &&
                              throttle > 0.015f)
                                 ? throttle
                                 : 0.0f;
        part.spool = lerpf(part.spool, target, 1.0f - std::exp(-7.5f * std::max(0.0f, dt)));
        if (part.spool < 0.01f && target == 0.0f) part.spool = 0.0f;
        const bool show = target > 0.01f && part.spool > 0.015f;
        const float expand =
            1.0f + smoothstepf(20000.0f, 90000.0f, std::max(0.0f, altitude)) * 0.55f;
        const float flicker = 1.0f + 0.035f * std::sin(sceneTime_ * 37.0f + part.refY);
        for (Node* flame : part.flames) {
            setFlame(flame, show);
            if (!show || !flame) continue;
            const float radial = (0.72f + 0.28f * part.spool) * (0.94f + 0.06f * expand);
            flame->scale = Vec3{radial, (0.12f + 0.88f * part.spool) * expand * flicker, radial};
        }
    }
}

void RocketFlight::setFlame(Node* node, bool visible) {
    if (!node) return;
    node->visible = visible;
}

void RocketFlight::updateEngineLight() {
    if (!light_ || !launched) return;
    Vec3 engine;
    const bool hasEngine = engineWorldPosition(&engine);
    const float level =
        std::max(std::max(0.0f, core_.spool), std::max(upper_.spool, boosters_.spool));
    if (hasEngine && level > 0.02f) {
        const Vec3 nose = quatRotate(q, Vec3{0.0f, 1.0f, 0.0f});
        light_->position = Vec3{engine.x - nose.x * 3.0f, engine.y - nose.y * 3.0f,
                                engine.z - nose.z * 3.0f};
        light_->color = Vec3{1.0f, 0.56f, 0.26f};
        light_->intensity = 2600.0f + 8800.0f * level;
        light_->radius = 105.0f;
    } else {
        light_->intensity = 0.0f;
    }
}

void RocketFlight::applyEnvironment() {
    const float alt = std::max(0.0f, altitude);
    Sky& sky = scene_->sky;
    Fog& fog = scene_->fog;
    const float space = smoothstepf(24000.0f, 92000.0f, alt);
    const float highAir = smoothstepf(3500.0f, 12000.0f, alt);
    // The volumetric cloud field sits a couple of kilometres up with a varying
    // local base and top, and the rocket flies through it, so keep the field
    // alive for the whole local-world ascent. It retires only in the final
    // hand-off window, where the scaled-space planet and its painted cloud
    // field take over.
    const float lowCloud =
        1.0f - smoothstepf(PLANET_VIEW_ALTITUDE - 1600.0f, PLANET_VIEW_ALTITUDE, alt);
    const float cirrus = 1.0f - smoothstepf(6500.0f, 11500.0f, alt);
    sky.starIntensity = starIntensity_ + space * 0.92f;
    sky.skyIntensity = lerpf(skyIntensity_, 0.055f, space);
    sky.cloudCoverage = cloudCoverage_ * lowCloud;
    sky.cloudDensity = cloudDensity_ * lowCloud;
    sky.cirrus = cirrus_ * cirrus;

    // Fog doubles as the local-world hand-off. Its height falloff means a
    // dense layer below the camera can swallow the terrain and sea while the
    // rocket (hundreds of metres away, tens of kilometres up) stays clear.
    const float veil =
        alt < PLANET_VIEW_ALTITUDE
            ? smoothstepf(PLANET_VIEW_ALTITUDE - 1700.0f, PLANET_VIEW_ALTITUDE, alt)
            : 1.0f - smoothstepf(PLANET_VIEW_ALTITUDE, PLANET_VIEW_ALTITUDE + 1800.0f, alt);
    auto fogComponent = [&](float c, int i) {
        const float out = lerpf(c, HIGH_FOG_COLOR[i], highAir);
        return lerpf(out, SPACE_FOG_COLOR[i], space);
    };
    fog.color = Vec3{fogComponent(fogColor_.x, 0), fogComponent(fogColor_.y, 1),
                     fogComponent(fogColor_.z, 2)};
    // The local height fog is designed for a ground-level camera: against a
    // surface tens of kilometres below, its exponential integral would bury
    // the planet proxy in haze. Retire the normal fog before the hand-off and
    // keep only the hand-off veil, which fades out above the planet.
    const float baseFog =
        fogDensity_ * (1.0f - smoothstepf(4200.0f, PLANET_VIEW_ALTITUDE, alt));
    fog.density = baseFog + veil * HANDOFF_FOG_DENSITY;

    // Above the local terrain's useful range, hand the view over to the
    // scaled-space planet.
    const bool planetView = alt >= PLANET_VIEW_ALTITUDE;
    if (planetView != planetView_) {
        planetView_ = planetView;
        if (environmentRoot_) environmentRoot_->visible = !planetView;
        if (planet_) {
            planet_->visible = planetView;
            if (Mesh* atmosphere = planet_->atmosphere()) {
                atmosphere->visible = planetView && !planet_->usesSatelliteMaps();
            }
        }
        scene_->camera.far = planetView ? PLANET_VIEW_FAR : cameraFar_;
    }
    if (planet_ && planetView) {
        // Satellite Earth carries its own limb haze in the shared planet
        // shader, just as it does in the orbit scene. The additive shell is the
        // procedural fallback's outer skin: only draw it once the camera is
        // outside the atmosphere.
        if (Mesh* atmosphere = planet_->atmosphere()) {
            atmosphere->visible =
                !planet_->usesSatelliteMaps() &&
                scene_->camera.position.y > PLANET_ATMOSPHERE + 2000.0f;
        }
    }
}

void RocketFlight::updateDebris(float dt) {
    if (debris_.empty()) return;
    for (Debris& d : debris_) {
        if (!d.node || !d.node->visible) continue;
        const float h = std::min(dt, 0.05f);
        d.vel.y -= G0 * h;
        d.pos = v3Add(d.pos, v3Scale(d.vel, h));
        d.q = rotateByBodyOmega(d.q, d.omega, h);
        d.node->position = d.pos;
        d.node->setQuaternion(d.q);
        if (d.pos.y < groundAt(d.pos.x, d.pos.z) + 0.5f) d.node->visible = false;
    }
}

float RocketFlight::groundAt(float x, float z) const {
    float g = std::max(terrainHeight(x, z), WATER_LEVEL);
    if (std::hypot(x, z) < 11.5f) g = std::max(g, TABLE_TOP);
    return g;
}

void RocketFlight::checkCollision() {
    if (!launched || crashed) return;
    if (altitude > 5000.0f) return;
    const bool boosters = boosters_.attached;
    const float half = boosters ? 6.8f : 3.0f;
    const Vec3 points[6] = {
        Vec3{0.0f, 0.0f, 0.0f},
        Vec3{0.0f, 20.0f, 0.0f},
        Vec3{0.0f, 40.0f, 0.0f},
        Vec3{0.0f, rocket_.topLocalY, 0.0f},
        Vec3{-half, 2.0f, 0.0f},
        Vec3{half, 2.0f, 0.0f},
    };
    for (const Vec3& local : points) {
        const Vec3 w = v3Add(rocket_.root->position, quatRotate(q, local));
        const float ground = groundAt(w.x, w.z);
        if (w.y < ground + 0.35f) {
            const long long rounded = (long long)std::floor(std::max(0.0f, w.y) + 0.5f);
            handleCrash("Ground contact at " + formatThousands(rounded) + " m.");
            return;
        }
    }
}

void RocketFlight::handleCrash(const std::string& detail) {
    if (crashed) return;
    crashed = true;
    warpIndex_ = 0;
    throttle = 0.0f;
    Part* parts[3] = {&boosters_, &core_, &upper_};
    for (Part* pp : parts) {
        Part& part = *pp;
        part.active = false;
        part.spool = 0.0f;
        for (Node* flame : part.flames) setFlame(flame, false);
    }
    if (light_) light_->intensity = 0.0f;
    emit("crash", "VEHICLE LOST", detail);
}

void RocketFlight::checkEvents() {
    if (crashed) return;
    const float alt = altitude;
    if (!flags_.liftoff && alt > 0.6f) {
        flags_.liftoff = true;
        emit("liftoff", "LIFTOFF", "Long Ascent 07 has left Pad 01.");
    }
    if (!flags_.tower && alt > 145.0f) {
        flags_.tower = true;
        padClearTime_ = sceneTime_;
        hasPadClearTime_ = true;
        emit("tower", "TOWER CLEARED", "The vehicle is clear of the service structure.");
    }
    if (!flags_.maxQ && maxQPeak_ > 9000.0f && maxQPeak_ > maxQ_ * 0.98f) {
        const float qdyn = 0.5f * 1.225f * std::exp(-std::max(0.0f, alt) / 8500.0f) *
                           std::pow(v3Len(vel), 2.0f);
        maxQ_ = std::max(maxQ_, maxQPeak_);
        if (qdyn < maxQPeak_ * 0.965f && missionTime > 4.0f) {
            flags_.maxQ = true;
            const long long kpa = (long long)std::floor(maxQPeak_ / 1000.0f + 0.5f);
            emit("maxq", "MAX Q",
                 "Peak dynamic pressure " + std::to_string(kpa) + " kPa.");
        }
    }
    if (!flags_.space && alt >= TARGET_ALTITUDE) {
        flags_.space = true;
        spaceReached = true;
        warpIndex_ = 0;
        emit("space", "SPACE REACHED", "Long Ascent 07 has passed 100 km.");
    }
}

// ---------------------------------------------------------------------------
// HUD data
// ---------------------------------------------------------------------------

StageState RocketFlight::stageInfo() const {
    StageState out;
    out.index = stageIndex_;
    out.total = kStagePlanCount;
    if (stageIndex_ >= 0 && stageIndex_ < kStagePlanCount) {
        const StagePlanEntry& next = kStagePlan[stageIndex_];
        out.number = stageIndex_ + 1;
        out.label = next.label;
        out.shortName = next.shortName;
        out.hint = next.hint;
        out.canStage = armed && !crashed;
        out.nextId = next.id;
    } else {
        out.number = kStagePlanCount;
        out.label = "FINAL STAGE \xC2\xB7 UPPER ENGINE";
        out.shortName = "FINAL STAGE";
        out.hint = "NO MORE STAGES";
        out.canStage = false;
        out.nextId.clear();
    }
    return out;
}

FlightAttitude RocketFlight::getAttitudeInfo() {
    FlightAttitude out;
    const Vec3 nose = quatRotate(q, Vec3{0.0f, 1.0f, 0.0f});
    const float h = std::hypot(nose.x, nose.z);
    out.nose = nose;
    out.pitchDeg = std::asin(clampf(nose.y, -1.0f, 1.0f)) * 180.0f / PI;
    if (h > 0.02f) {
        out.hasHeading = true;
        const float heading = std::atan2(nose.x, -nose.z) * 180.0f / PI;
        out.headingDeg = std::fmod(heading + 360.0f, 360.0f);
    } else {
        out.hasHeading = false;
        out.headingDeg = 0.0f;
    }
    return out;
}

NavballState RocketFlight::getNavballState() {
    NavballState out;
    out.q = q;
    out.velocity = vel;
    out.speed = v3Len(vel);
    out.sasOn = sasOn;
    out.sasMode = sasMode;
    out.altitude = altitude;
    out.launched = launched;
    out.crashed = crashed;
    return out;
}

FlightFuel RocketFlight::getFuel() const {
    FlightFuel out;
    auto fill = [](const Part& part, FuelState& state) {
        state.attached = part.attached;
        state.active = part.active;
        state.fraction =
            part.propMax > 0.0f ? clampf(part.prop / part.propMax, 0.0f, 1.0f) : 0.0f;
        state.prop = part.prop;
        state.propMax = part.propMax;
    };
    fill(boosters_, out.boosters);
    fill(core_, out.core);
    fill(upper_, out.upper);
    return out;
}

FlightSummary RocketFlight::getSummary() {
    FlightSummary out;
    out.missionTime = missionTime;
    out.maxAltitude = maxAltitude_;
    out.maxSpeed = maxSpeed_;
    out.maxQ = maxQPeak_;
    out.altitude = altitude;
    out.crashed = crashed;
    out.spaceReached = spaceReached;
    return out;
}

BallisticApex RocketFlight::ballisticApex() const {
    BallisticApex out;
    const float alt = std::max(0.0f, altitude);
    const float vy = vel.y;
    out.altitude = std::max(alt, maxAltitude_);
    out.seconds = 0.0f;
    out.escape = false;
    out.past = vy <= 1.0f;
    if (!launched || crashed || vy <= 1.0f) return out;

    const float mu = G0 * PLANET_RADIUS * PLANET_RADIUS;
    const float r0 = PLANET_RADIUS + alt;
    const float energy = 0.5f * vy * vy - mu / r0;
    if (energy >= 0.0f) {
        out.altitude = std::numeric_limits<float>::infinity();
        out.seconds = std::numeric_limits<float>::infinity();
        out.escape = true;
        out.past = false;
        return out;
    }
    const float rAp = -mu / energy;
    const int steps = 28;
    const float dr = (rAp - r0) / float(steps);
    float seconds = 0.0f;
    for (int i = 0; i < steps; i++) {
        const float r = r0 + (float(i) + 0.5f) * dr;
        const float speed = std::sqrt(std::max(2.0f * (energy + mu / r), 1e-6f));
        seconds += dr / speed;
    }
    out.altitude = std::max(alt, rAp - PLANET_RADIUS);
    out.seconds = seconds;
    out.escape = false;
    out.past = false;
    return out;
}

OrbitDisplay RocketFlight::orbitDisplay() const {
    OrbitDisplay out;
    const float mu = G0 * PLANET_RADIUS * PLANET_RADIUS;
    const float radius = std::max(1.0f, PLANET_RADIUS + std::max(0.0f, altitude));
    out.radius = radius;

    // The map is a planar radial/prograde plot. Pick +X (prograde) from the
    // craft's horizontal velocity, falling back to its horizontal offset and
    // then to the nose direction so the craft icon stays upright and readable
    // on the pad.
    const Vec3 noseWorld = quatRotate(q, Vec3{0.0f, 1.0f, 0.0f});
    float hx = vel.x;
    float hz = vel.z;
    float hlen = std::hypot(hx, hz);
    if (hlen < 0.01f) {
        hx = pos.x;
        hz = pos.z;
        hlen = std::hypot(hx, hz);
    }
    if (hlen < 0.01f) {
        hx = noseWorld.x;
        hz = noseWorld.z;
        hlen = std::hypot(hx, hz);
    }
    if (hlen < 0.01f) {
        hx = 1.0f;
        hz = 0.0f;
        hlen = 1.0f;
    }
    hx /= hlen;
    hz /= hlen;

    const float vt = std::max(0.0f, vel.x * hx + vel.z * hz);
    const float vr = vel.y;
    const float speed2 = vt * vt + vr * vr;
    const float energy = 0.5f * speed2 - mu / radius;
    const float ePrograde = -(radius * vr * vt) / mu;
    const float eRadial = (radius * vt * vt - mu) / mu;
    out.eccentricity = std::hypot(ePrograde, eRadial);
    out.bound = launched && !crashed && energy < 0.0f;
    if (out.bound) {
        out.semiMajor = -mu / (2.0f * energy);
        out.apoapsisRadius = out.semiMajor * (1.0f + out.eccentricity);
        out.periapsisRadius = out.semiMajor * (1.0f - out.eccentricity);
        if (out.eccentricity > 1e-5f) {
            out.periapsisAngle = std::atan2(ePrograde, eRadial);
        }
    }

    Vec3 nose{noseWorld.x * hx + noseWorld.z * hz, noseWorld.y, 0.0f};
    const float noseLen = v3Len(nose);
    if (noseLen > 1e-4f) out.nose = v3Scale(nose, 1.0f / noseLen);
    return out;
}

FlightHudState RocketFlight::getHudState() {
    const float mass = currentMass();
    const float grav =
        G0 * std::pow(EARTH_RADIUS / (EARTH_RADIUS + std::max(0.0f, altitude)), 2.0f);
    const float thrust = currentThrust();

    FlightHudState out;
    if (crashed) {
        out.phase = "VEHICLE LOST";
    } else if (spaceReached) {
        out.phase = "SPACE REACHED";
    } else if (launched) {
        out.phase = (thrust > 1.0f && throttle > 0.01f) ? "POWERED ASCENT" : "COAST";
    } else {
        out.phase = "PRE-IGNITION";
    }
    out.altitude = altitude;
    out.verticalSpeed = vel.y;
    out.speed = v3Len(vel);
    out.downrange = std::hypot(pos.x, pos.z);
    out.twr = mass > 1.0f ? thrust / (mass * grav) : 0.0f;
    out.mass = mass / 1000.0f;
    out.throttle = throttle;
    out.missionTime = missionTime;
    out.timeWarp = timeWarp();
    out.sasOn = sasOn;
    out.sasMode = sasMode;
    out.sasModeLabel = kSasLabels[(sasMode >= 0 && sasMode < 5) ? sasMode : 0];
    out.rcsOn = rcsOn;
    out.fuel = getFuel();
    out.stage = stageInfo();
    const BallisticApex apex = ballisticApex();
    out.thrust = thrust;
    out.engineOn = thrust > 1.0f && throttle > 0.01f;
    out.apoapsis = apex.altitude;
    out.timeToApoapsis = apex.seconds;
    out.apexEscape = apex.escape;
    out.apexPast = apex.past;
    out.launched = launched;
    out.crashed = crashed;
    out.spaceReached = spaceReached;
    out.target = TARGET_ALTITUDE;
    out.maxQPeak = maxQPeak_;

    // Staging stack: ideal sequential delta-v from the propellant and dry
    // masses still attached. As a stage's propellant is spent, its dry mass
    // is dropped before the next stage, mirroring the real separation order.
    const Part* parts[3] = {&boosters_, &core_, &upper_};
    float remainingMass = 0.0f;
    for (const Part* pp : parts) {
        const Part& part = *pp;
        if (part.attached) remainingMass += part.dry + part.prop;
    }
    for (int i = 0; i < 3; i++) {
        const Part& part = *parts[i];
        StageDeltaV& readout = out.stageParts[size_t(i)];
        readout.attached = part.attached;
        readout.active = part.active && part.prop > 0.0f;
        readout.propellant =
            part.propMax > 0.0f ? clampf(part.prop / part.propMax, 0.0f, 1.0f) : 0.0f;
        readout.deltaV = 0.0f;
        if (!part.attached) continue;
        const float m0 = std::max(remainingMass, 1.0f);
        const float m1 = std::max(m0 - part.prop, 1.0f);
        readout.deltaV = part.isp * G0 * std::log(m0 / m1);
        remainingMass = std::max(m1 - part.dry, 1.0f);
        out.deltaVTotal += readout.deltaV;
    }

    // Proper acceleration (what a cockpit accelerometer would read): thrust and
    // drag only, not gravity. On the pad the hold-down structure supplies 1 g.
    const float speed = out.speed;
    const Vec3 nose = quatRotate(q, Vec3{0.0f, 1.0f, 0.0f});
    Vec3 proper{0.0f, 0.0f, 0.0f};
    if (mass > 1.0f) {
        proper = v3Scale(nose, thrust / mass);
        if (speed > 0.01f) {
            const float rho = 1.225f * std::exp(-std::max(0.0f, altitude) / 8500.0f);
            const float dragPerMass = 0.5f * rho * speed * DRAG_AREA / mass;
            proper = v3Sub(proper, v3Scale(vel, dragPerMass));
        }
    }
    out.gForce = launched && !crashed ? v3Len(proper) / G0 : 1.0f;
    return out;
}

} // namespace game
