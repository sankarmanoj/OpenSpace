// Long Ascent — integration hangar and mission-control annex.
#pragma once

#include "game/core/object.hpp"

namespace game {

struct MeridianMaterials;

/** Integration hall with its vaulted roof, sliding door, annex, dishes and facade graphics. */
class Hangar final : public Object {
public:
    explicit Hangar(MeridianMaterials& materials);
};

} // namespace game
