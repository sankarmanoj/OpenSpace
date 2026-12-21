// Long Ascent — internal Meridian construction helpers shared by several
// object implementations (decals, illuminated signs and their materials).
#pragma once

#include <string>

#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"
#include "pookoo/scene.hpp"

namespace game {
namespace meridian {

/** Alpha-tested decal mesh (no shadow casting, transparent). The parent keeps ownership. */
pookoo::Mesh* addDecal(pookoo::Node* parent, const std::string& name, const pookoo::Geometry& geometry,
                       pookoo::Material* material, const pookoo::Vec3& base = {0.0f, 0.0f, 0.0f});

/** Transparent double-sided decal material for a texture asset. */
pookoo::Material* decalMaterial(pookoo::TextureAsset* asset, const std::string& name,
                                const std::string& color = "#ffffff", float roughness = 0.42f,
                                float clearcoat = 0.25f, float opacity = 1.0f, float lodBias = 1.6f);

/** Self-lit sign material: the texture drives both base colour and emission. */
pookoo::Material* ledSignMaterial(pookoo::TextureAsset* asset, float intensity = 2.2f,
                                  const std::string& name = "led-sign");

/** Flat facade sign board with its own base-colour material. */
pookoo::Mesh* signBoard(pookoo::TextureAsset* asset, float x, float y, float z, float w, float h,
                        const std::string& name = "sign-board");

/** An LED sign quad at an arbitrary position/orientation in the world. */
pookoo::Mesh* worldSign(pookoo::TextureAsset* asset, const pookoo::Vec3& center, const pookoo::Vec3& u,
                        const pookoo::Vec3& v, float intensity = 2.2f, const std::string& name = "world-sign");

} // namespace meridian
} // namespace game
