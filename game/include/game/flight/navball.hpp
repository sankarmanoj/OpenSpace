// Long Ascent — navball HUD renderer.
#pragma once

#include "game/flight/flight.hpp"
#include "pookoo/canvas2d.hpp"

namespace game {

/** Draws the navball into an existing canvas (app-owned HUD canvas). */
void drawNavball(pookoo::Canvas2D& canvas, const NavballState& state);

} // namespace game
