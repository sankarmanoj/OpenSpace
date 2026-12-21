// Long Ascent — navball HUD renderer.
#pragma once

#include "game/flight/flight.hpp"
#include "pookoo/canvas2d.hpp"

namespace game {

/** Draws the navball into a HUD-owned offscreen canvas. */
void drawNavball(pookoo::Canvas2D& canvas, const NavballState& state);

} // namespace game
