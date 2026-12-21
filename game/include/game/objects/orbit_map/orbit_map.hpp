// Long Ascent — orbit-map overlay: full orbit ellipse, apsides and craft marker.
#pragma once

#include "game/core/object.hpp"

namespace pookoo {
struct Mesh;
struct PerspectiveCamera;
} // namespace pookoo

namespace game {

struct OrbitDisplay;

/**
 * Renders the complete projected orbit around the planet: a luminous ellipse
 * through the pod, Ap/Pe markers and a craft marker. The scene toggles this
 * object on for the Orbit Map camera (and during pilot map mode) and feeds it
 * the latest orbital elements every frame.
 */
class OrbitMap final : public Object {
public:
    OrbitMap();

    void sync(const OrbitDisplay& orbit, const pookoo::PerspectiveCamera& camera);

private:
    pookoo::Mesh* path_ = nullptr;
    pookoo::Mesh* craftMarker_ = nullptr;
    pookoo::Mesh* apoMarker_ = nullptr;
    pookoo::Mesh* periMarker_ = nullptr;
    pookoo::Mesh* craftLabel_ = nullptr;
    pookoo::Mesh* apoLabel_ = nullptr;
    pookoo::Mesh* periLabel_ = nullptr;
};

} // namespace game
