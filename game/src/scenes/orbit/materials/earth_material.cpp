// Long Ascent — Earth surface materials for the low-orbit scene.
#include "earth_material.hpp"

#include "../textures/earth_textures.hpp"
#include "game/core/world_constants.hpp"

namespace game::orbit {

using namespace pookoo;

Material* buildEarthMaterial(TextureAsset* day, TextureAsset* clouds, TextureAsset* night) {
    return material("orbit-earth")
        .shader("planet").color("#ffffff").roughness(0.8f).metallic(0.0f)
        .shadows(false, false)
        .params(PLANET_RADIUS, 1.0f, 0.00018f, 1.0f)
        .baseColor(day).normalMap(clouds).ormMap(night)
        .build();
}

void applyOrbitFallbackMaterial(Material* surfaceMaterial) {
    if (!surfaceMaterial) return;
    surfaceMaterial->color = {0.68f, 0.72f, 0.78f};
    if (TextureAsset* thinMask = clearOrbitClouds(surfaceMaterial->textures[TextureEmissive])) {
        surfaceMaterial->textures[TextureEmissive] = thinMask;
    }
}

} // namespace game::orbit
