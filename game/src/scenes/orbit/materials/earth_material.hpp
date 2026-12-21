// Long Ascent — Earth surface materials for the low-orbit scene.
// Internal to the orbit scene: not part of the public game headers.
#pragma once

#include "pookoo/material.hpp"

namespace game::orbit {

/** Satellite-map Earth surface material: day albedo, cloud normal/roughness, night lights. */
pookoo::Material* buildEarthMaterial(pookoo::TextureAsset* day, pookoo::TextureAsset* clouds,
                                     pookoo::TextureAsset* night);

/**
 * Fallback when the page's Earth canvases failed to load: dim the procedural
 * Nerid planet and clear the shared launch-cloud mask channel.
 */
void applyOrbitFallbackMaterial(pookoo::Material* surfaceMaterial);

} // namespace game::orbit
