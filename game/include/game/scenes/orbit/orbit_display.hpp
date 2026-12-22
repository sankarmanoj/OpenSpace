// Long Ascent — orbital state snapshot used by the orbit-map visualization.
#pragma once

#include "pookoo/math.hpp"

namespace game {

/**
 * Planar orbital elements in the orbit scene's display frame: +X is prograde,
 * +Y is radially outward from the planet. periapsisAngle is measured from the
 * current radial direction (+Y) toward prograde (+X).
 */
struct OrbitDisplay {
    bool bound = true;
    float radius = 0.0f;
    float eccentricity = 0.0f;
    float semiMajor = 0.0f;
    float apoapsisRadius = 0.0f;
    float periapsisRadius = 0.0f;
    float periapsisAngle = 0.0f;
    /** Pod nose direction in the same frame, used by the map craft icon. */
    pookoo::Vec3 nose{0.0f, 1.0f, 0.0f};
};

} // namespace game
