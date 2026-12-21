// Long Ascent — propellant tank farm (LOX and CH4 spheres).
#pragma once

#include "game/core/object.hpp"

namespace game {

struct MeridianMaterials;

/** The two spherical propellant tanks, support legs, pipework, walkways and signs. */
class TankFarm final : public Object {
public:
    explicit TankFarm(MeridianMaterials& materials);
};

} // namespace game
