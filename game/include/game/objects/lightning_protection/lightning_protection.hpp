// Long Ascent — lightning protection masts and overhead conductors.
#pragma once

#include "game/core/object.hpp"

namespace game {

struct MeridianMaterials;

/** Three tall lightning masts around the pad with catenary conductors to the tower roof. */
class LightningProtection final : public Object {
public:
    explicit LightningProtection(MeridianMaterials& materials);
};

} // namespace game
