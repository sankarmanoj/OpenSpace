// Long Ascent — shared Meridian decal and signage helpers.
#include "scenes/meridian/common.hpp"

#include <string>

#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"

namespace game {
namespace meridian {

using namespace pookoo;

Mesh* addDecal(Node* parent, const std::string& name, const Geometry& geometry, Material* mat,
               const Vec3& base) {
    Mesh* mesh = new Mesh(new Geometry(geometry), mat, name, false, true);
    mesh->position = base;
    parent->add(mesh);
    return mesh;
}

Material* decalMaterial(TextureAsset* asset, const std::string& name, const std::string& color,
                        float roughness, float clearcoat, float opacity, float lodBias) {
    return material(name)
        .color(color)
        .roughness(roughness)
        .clearcoat(clearcoat)
        .clearcoatRoughness(0.2f)
        .transparent(true)
        .side("double")
        .shadows(false, true)
        .baseColor(asset)
        .opacity(opacity)
        .lodBias(lodBias)
        .build();
}

Material* ledSignMaterial(TextureAsset* asset, float intensity, const std::string& name) {
    return material(name)
        .color("#000000").roughness(0.46f).metallic(0.05f)
        .emissive("#ffffff").emissiveIntensity(intensity)
        .baseColor(asset).emissiveMap(asset)
        .side("double").shadows(false, true).detail(0.1f, 8.0f).build();
}

Mesh* signBoard(TextureAsset* asset, float x, float y, float z, float w, float h,
                const std::string& name) {
    Material* mat = material(name)
        .color("#ffffff").roughness(0.5f).metallic(0.1f)
        .baseColor(asset).side("double").shadows(false, true).build();
    return new Mesh(new Geometry(quadGeometry({x, y, z}, {w, 0.0f, 0.0f}, {0.0f, h, 0.0f})), mat, name, false, true);
}

Mesh* worldSign(TextureAsset* asset, const Vec3& center, const Vec3& u, const Vec3& v,
                float intensity, const std::string& name) {
    return new Mesh(new Geometry(quadGeometry(center, u, v)), ledSignMaterial(asset, intensity, name), name, false, true);
}

} // namespace meridian
} // namespace game
