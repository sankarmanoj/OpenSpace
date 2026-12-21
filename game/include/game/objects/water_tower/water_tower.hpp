// Long Ascent — deluge water tower.
#pragma once

#include "game/core/object.hpp"

namespace game {

struct MeridianMaterials;

/** The elevated water tank on its braced legs, riser, ladder and facility sign. */
class WaterTower final : public Object {
public:
    explicit WaterTower(MeridianMaterials& materials);
};

} // namespace game
