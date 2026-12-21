// Long Ascent — materials for the Rocket Pod in Orbit scene.
// Internal to the orbit scene: not part of the public game headers.
#pragma once

#include <string>

#include "pookoo/material.hpp"

namespace game::orbit {

struct PodMaterials {
    pookoo::Material* ceramic = nullptr;
    pookoo::Material* module = nullptr;
    pookoo::Material* metal = nullptr;
    pookoo::Material* dark = nullptr;
    pookoo::Material* frame = nullptr;
    pookoo::Material* glass = nullptr;
    pookoo::Material* gold = nullptr;
    pookoo::Material* solar = nullptr;
    pookoo::Material* orange = nullptr;
    pookoo::Material* nozzle = nullptr;
    pookoo::Material* nozzleInner = nullptr;
    pookoo::Material* beacon = nullptr;
};

PodMaterials buildPodMaterials();

/** A painted, fully opaque nameplate material (base colour texture). */
pookoo::Material* podPlaqueMaterial(pookoo::TextureAsset* tex, const std::string& name);

/** An alpha-cutout badge material (base colour texture). */
pookoo::Material* podBadgeMaterial(pookoo::TextureAsset* tex, const std::string& name);

} // namespace game::orbit
