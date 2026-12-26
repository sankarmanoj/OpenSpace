// Long Ascent — orbit-map overlay: full orbit ellipse, apsides and craft icon.
#pragma once

#include <string>

#include "game/core/object.hpp"

namespace pookoo {
struct Mesh;
struct PerspectiveCamera;
} // namespace pookoo

namespace game {

struct OrbitDisplay;

/**
 * Renders the complete projected orbit around the planet: a luminous ellipse
 * through the pod, apoapsis/periapsis markers and an attitude-aware craft
 * icon. The scene toggles this object on for the Orbit Map camera (and during
 * pilot map mode) and feeds it the latest orbital elements every frame.
 */
class OrbitMap final : public Object {
public:
    /**
     * @param craftName    label painted beside the tracked craft
     * @param launchVehicle use the launch-vehicle silhouette rather than the
     *                      RP-01 pod icon (the Meridian flight map draws the
     *                      Long Ascent 07 stack)
     */
    explicit OrbitMap(const std::string& craftName = "RP-01", bool launchVehicle = false);

    void sync(const OrbitDisplay& orbit, const pookoo::PerspectiveCamera& camera);

private:
    pookoo::Mesh* path_ = nullptr;
    pookoo::Mesh* craftIcon_ = nullptr;
    pookoo::Mesh* apoMarker_ = nullptr;
    pookoo::Mesh* periMarker_ = nullptr;
    pookoo::Mesh* craftLabel_ = nullptr;
    pookoo::Mesh* apoLabel_ = nullptr;
    pookoo::Mesh* periLabel_ = nullptr;
};

} // namespace game
