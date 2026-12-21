// Long Ascent — ground support vehicles and equipment.
#pragma once

#include "game/core/object.hpp"

namespace game {

struct MeridianMaterials;

/** The fuel tanker, utility pickups, equipment containers and cable reels around the apron. */
class GroundSupport final : public Object {
public:
    explicit GroundSupport(MeridianMaterials& materials);
};

} // namespace game
