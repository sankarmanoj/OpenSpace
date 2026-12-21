// Long Ascent — orbital state snapshot used by the orbit-map visualization.
#pragma once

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
};

} // namespace game
