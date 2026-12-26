// Long Ascent — shared Earth surface material and globe rig.
#pragma once

#include <string>

#include "pookoo/material.hpp"

namespace pookoo {
struct Node;
}

namespace game {
class NeridPlanet;
}

namespace game::orbit {

/** Satellite-map Earth surface material: day albedo, cloud normal/roughness, night lights. */
pookoo::Material* buildEarthMaterial(pookoo::TextureAsset* day, pookoo::TextureAsset* clouds,
                                     pookoo::TextureAsset* night);

/**
 * Fallback when the page's Earth canvases failed to load: dim the procedural
 * Nerid planet and clear the shared launch-cloud mask channel.
 */
void applyOrbitFallbackMaterial(pookoo::Material* surfaceMaterial);

struct EarthGlobeRig {
    pookoo::Node* tilt = nullptr;
    pookoo::Node* spin = nullptr;
};

/**
 * Reparents a NeridPlanet's surface and atmosphere under the same tilted,
 * spinning Earth rig in every scene. `prefix` keeps the node names distinct.
 */
EarthGlobeRig attachEarthGlobe(game::NeridPlanet& planet, const std::string& prefix);

} // namespace game::orbit
