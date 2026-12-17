// Long Ascent — Rocket Pod in Orbit scene (C++ game code).
#pragma once

#include <vector>

#include "longascent/meridian.hpp"
#include "pookoo/scene.hpp"

namespace longascent {

/** Low orbit altitude above the 600 km Nerid globe, in metres. */
inline constexpr float ORBIT_ALTITUDE = 120000.0f;

struct OrbitWorld {
    Scene* scene = nullptr;
    PlanetHandles planet;
    Node* planetRoot = nullptr;
    Node* podRoot = nullptr;
    Material* beaconMaterial = nullptr;
};

/** Builds the free-flying rocket pod scene in orbit above Nerid. Caller owns the returned world. */
OrbitWorld* buildOrbitScene();

/** Camera framings for the orbit scene. */
const std::vector<CameraPreset>& orbitCameraPresets();

} // namespace longascent
