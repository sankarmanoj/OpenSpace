// Long Ascent — scene-level GPU particle emitters for the Meridian complex.
#pragma once

#include "pookoo/scene.hpp"

namespace game {
namespace meridian {

/**
 * Deluge steam drifting across the pad and cold vapour venting from the rocket.
 * Replaces scene.fx with those two systems (as the scene did historically).
 */
void addSteam(pookoo::Scene& scene);

/**
 * The dynamic flight-smoke bank used by the flight controller. Appended to
 * scene.fx and returned so the scene can hand it to flight (flight also finds
 * it by name "flight-smoke").
 */
pookoo::FxSystem* addFlightSmoke(pookoo::Scene& scene);

} // namespace meridian
} // namespace game
