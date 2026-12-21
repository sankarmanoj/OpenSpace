// Long Ascent — a single floodlight mast.
#pragma once

#include "game/core/object.hpp"

namespace game {

struct MeridianMaterials;

/** One floodlight mast: concrete base, column, ladder and a six-lamp truss bank. */
class FloodlightMast final : public Object {
public:
    FloodlightMast(MeridianMaterials& materials, float x, float z, float yaw, float height = 27.0f);
};

} // namespace game
