// Long Ascent — coastal grass, scrub and rock scatter.
#pragma once

#include "game/core/object.hpp"

namespace game {

struct MeridianMaterials;

/** Grass cards, bush cards and weathered boulders scattered around the complex. */
class Vegetation final : public Object {
public:
    explicit Vegetation(MeridianMaterials& materials);
};

} // namespace game
