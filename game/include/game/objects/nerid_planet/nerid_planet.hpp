// Long Ascent — scaled-space planet proxy shared by the Meridian flight
// hand-off and the low-orbit scene.
#pragma once

#include "game/core/object.hpp"

namespace game {

class NeridPlanet final : public Object {
public:
    /**
     * @param visible    initial visibility (the Meridian planet is hidden until
     *                   the local world hands off at altitude)
     * @param procedural generate the built-in Nerid atlas and material; pass
     *                   false when the caller supplies its own surface material
     *                   (the orbit scene's Earth maps).
     */
    explicit NeridPlanet(bool visible = false, bool procedural = true);

    pookoo::Mesh* surface() const noexcept { return surface_; }
    pookoo::Mesh* atmosphere() const noexcept { return atmosphere_; }
    void setSurfaceMaterial(pookoo::Material* material, bool satelliteMaps = false) noexcept;
    bool usesSatelliteMaps() const noexcept { return usesSatelliteMaps_; }

private:
    pookoo::Mesh* surface_ = nullptr;
    pookoo::Mesh* atmosphere_ = nullptr;
    bool usesSatelliteMaps_ = false;
};

} // namespace game
