// Long Ascent — Meridian Launch Complex scene (C++ game code).
#pragma once

#include <string>
#include <vector>

#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"
#include "pookoo/scene.hpp"

namespace longascent {

using namespace pookoo;

inline constexpr float WATER_LEVEL = -6.2f;
inline constexpr float PAD_TOP = 3.0f;
inline constexpr float TABLE_TOP = 14.0f;
inline constexpr float ROCKET_BASE = 15.0f;

inline constexpr float PLANET_RADIUS = 600000.0f;
inline constexpr float PLANET_ATMOSPHERE = 70000.0f;
inline constexpr float PLANET_VIEW_ALTITUDE = 6000.0f;
inline constexpr float PLANET_VIEW_FAR = 2400000.0f;

struct CameraPreset {
    std::string id;
    std::string label;
    std::string kicker;
    std::string title;
    std::string badge;
    std::string subtitle;
    Vec3 position{0, 0, 0};
    Vec3 target{0, 0, 0};
    float fovY = 42.0f;
    Vec3 drift{0.012f, 0.0045f, 0.05f};
};

const std::vector<CameraPreset>& cameraPresets();

/** CPU height field used by the game (flight collisions, scene building). */
float terrainHeight(float x, float z);
float roadCenterX(float z);

struct RocketStageHandles {
    Node* node = nullptr;
    Node* flame = nullptr;
    Vec3 exit{0, 0, 0};
    float refY = 0.0f;
    float exitY = 0.0f;
};

struct RocketBoosterHandles {
    std::vector<Node*> nodes;
    std::vector<Node*> flames;
    std::vector<Vec3> exits;
    float refY = 0.0f;
    float exitY = 0.0f;
};

struct RocketHandles {
    Vec3 base{0, ROCKET_BASE, 0};
    float topY = 0.0f;
    float topLocalY = 0.0f;
    Node* root = nullptr;
    RocketStageHandles core;
    RocketStageHandles upper;
    RocketBoosterHandles boosters;
};

struct PlanetHandles {
    Node* root = nullptr;
    Node* surface = nullptr;
    Node* atmosphere = nullptr;
    float radius = PLANET_RADIUS;
    float atmosphereTop = PLANET_ATMOSPHERE;
};

struct MeridianWorld {
    Scene* scene = nullptr;
    RocketHandles rocket;
    Node* environmentRoot = nullptr;
    PlanetHandles planet;
    FxSystem* smoke = nullptr;
};

/** Builds the complete Meridian Launch Complex scene. Caller owns the returned world. */
MeridianWorld* buildMeridianScene();

/**
 * Builds the shared 600 km Nerid planet proxy under the scene root. The orbit
 * scene reuses the same atlas; the two scene builders share the generated
 * texture assets so a system never pays for it twice.
 */
PlanetHandles buildNeridPlanet(Scene* scene, bool visible = false);

} // namespace longascent
