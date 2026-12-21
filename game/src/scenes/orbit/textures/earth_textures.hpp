// Long Ascent — Earth satellite-map textures for the orbit scene.
// Internal to the orbit scene: not part of the public game headers.
#pragma once

#include "pookoo/material.hpp"

namespace game::orbit {

/**
 * Reads one of the preloaded Earth canvases from the page (`__earthAssets`).
 * Returns null when the image failed to load, in which case the scene keeps
 * the procedural globe.
 */
pookoo::TextureAsset* earthCanvasTexture(const char* key, bool srgb, const char* label);

/**
 * Clears the green channel of the shared procedural planet mask so the orbit
 * scene shows the real coastlines instead of the launch cloud deck.
 */
pookoo::TextureAsset* clearOrbitClouds(const pookoo::TextureAsset* src);

} // namespace game::orbit
