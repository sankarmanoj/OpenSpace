// Long Ascent — Earth surface materials for the low-orbit scene.
#include "earth_material.hpp"

#include "../orbit_constants.hpp"
#include "../textures/earth_textures.hpp"
#include "game/core/world_constants.hpp"
#include "game/objects/nerid_planet/nerid_planet.hpp"
#include "pookoo/scene.hpp"

#include <cmath>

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

EarthGlobeRig attachEarthGlobe(NeridPlanet& planet, const std::string& prefix) {
    EarthGlobeRig rig;
    Mesh* surface = planet.surface();
    Mesh* atmosphere = planet.atmosphere();
    if (!surface || !atmosphere) return rig;

    rig.tilt = new Node(prefix + "-earth-tilt");
    rig.spin = new Node(prefix + "-earth-spin");
    planet.rotation = {0.0f, 0.0f, 0.0f};
    rig.tilt->position = {0.0f, -PLANET_RADIUS, 0.0f};
    rig.tilt->rotation = {orbit::EARTH_TILT - PI / 2.0f, 0.0f, 0.0f};
    rig.spin->rotation = {0.0f, orbit::EARTH_SPIN_START, 0.0f};
    planet.remove(surface);
    planet.remove(atmosphere);
    surface->position = {0.0f, 0.0f, 0.0f};
    surface->rotation = {0.0f, 0.0f, 0.0f};
    atmosphere->position = {0.0f, 0.0f, 0.0f};
    atmosphere->rotation = {0.0f, 0.0f, 0.0f};
    rig.spin->add(surface);
    rig.spin->add(atmosphere);
    rig.tilt->add(rig.spin);
    planet.add(rig.tilt);
    surface->dynamic = true;
    return rig;
}

} // namespace game::orbit
