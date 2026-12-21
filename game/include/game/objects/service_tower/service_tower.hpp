// Long Ascent — Meridian umbilical service tower.
#pragma once

#include "game/core/object.hpp"

namespace game {

struct MeridianMaterials;

/** Lattice umbilical tower, swing arms, elevator, floodlight banks and hammerhead crane. */
class ServiceTower final : public Object {
public:
    explicit ServiceTower(MeridianMaterials& materials);
};

} // namespace game
