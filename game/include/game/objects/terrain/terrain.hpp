// Long Ascent — Meridian terrain heightfield, coastline and sea.
#pragma once

#include "game/core/object.hpp"

namespace game {

struct MeridianMaterials;

/**
 * CPU height field shared by flight collisions, object placement and the
 * terrain/ocean shaders.
 */
float terrainHeight(float x, float z);

/** Centre line (in X) of the service road at a given Z. */
float roadCenterX(float z);

/**
 * The local landscape: terrain mesh, Nerid sea, shoreline height map and the
 * CPU height field lookup. The height functions above are free functions so
 * the flight controller and the orbit hand-off can sample them directly.
 */
class Terrain final : public Object {
public:
    explicit Terrain(MeridianMaterials& materials);

    /** CPU height map sampled by the ocean shader for shoreline colour and foam. */
    pookoo::TextureAsset* shoreMap() const noexcept { return shoreMap_; }

    /** Scene terrain-map placement (x0, z0, 1/width, 1/depth). */
    static pookoo::Vec4 shoreMapTransform() noexcept;
    /** Scene terrain-map height range (min, max, water level, unused). */
    static pookoo::Vec4 shoreMapRange() noexcept;

private:
    pookoo::TextureAsset* shoreMap_ = nullptr;
};

} // namespace game
