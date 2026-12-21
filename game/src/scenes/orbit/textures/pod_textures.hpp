// Long Ascent — paint, foil and photovoltaic textures for the orbit pod.
// Internal to the orbit scene: not part of the public game headers.
#pragma once

#include "pookoo/material.hpp"

namespace game::orbit {

/** Painted, fully opaque "RP-01" nameplate. */
pookoo::TextureAsset* plaqueTexture();

/** Clean blue photovoltaic grid for the two solar wings. */
pookoo::TextureAsset* solarTexture();

/** Creased thermal-blanket gold foil. */
pookoo::TextureAsset* goldFoilTexture();

/** Transparent orbital emblem badge. */
pookoo::TextureAsset* emblemTexture();

} // namespace game::orbit
