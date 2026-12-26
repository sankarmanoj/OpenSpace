// Long Ascent — shared Earth satellite-map textures.
// Used by both the low-orbit scene and the high-altitude launch hand-off.
#pragma once

#include "pookoo/material.hpp"

namespace game::orbit {

/** The three satellite maps, cached for the lifetime of the page. */
struct EarthTextureSet {
    pookoo::TextureAsset* day = nullptr;
    pookoo::TextureAsset* clouds = nullptr;
    pookoo::TextureAsset* night = nullptr;

    bool ready() const noexcept { return day && clouds && night; }
};

/**
 * Reads one of the preloaded Earth canvases from the page (`__earthAssets`).
 * Returns null when the image failed to load, in which case the scene keeps
 * the procedural globe.
 */
pookoo::TextureAsset* earthCanvasTexture(const char* key, bool srgb, const char* label);

/**
 * Returns the shared satellite texture set. The maps are converted from the
 * page's canvases once, then retained here so either scene can use the same
 * imagery even after the page canvases are released.
 */
const EarthTextureSet& earthTextures();

/**
 * Clears the green channel of the shared procedural planet mask so the
 * satellite-map fallback shows the real coastlines instead of the launch cloud
 * deck.
 */
pookoo::TextureAsset* clearOrbitClouds(const pookoo::TextureAsset* src);

} // namespace game::orbit
