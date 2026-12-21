// Long Ascent — Meridian launch pad, apron, site paving and launch table.
#pragma once

#include "game/core/object.hpp"

namespace game {

struct MeridianMaterials;

/** Pad deck and walls, apron, service road, site paving, deck railings and the steel launch table. */
class LaunchPad final : public Object {
public:
    explicit LaunchPad(MeridianMaterials& materials);
};

} // namespace game
