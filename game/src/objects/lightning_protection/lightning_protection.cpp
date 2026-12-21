// Long Ascent — Meridian lightning protection masts and overhead conductors.
#include "game/objects/lightning_protection/lightning_protection.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "game/common/part_map.hpp"
#include "game/objects/terrain/terrain.hpp"
#include "game/scenes/meridian/materials/materials.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"

namespace game {

using namespace pookoo;

namespace {

Vec3 buildLightningMast(Node* parent, MeridianMaterials& m, float x, float z, float height) {
    PartMap pm;
    pm.get(m.apron).addBox(2.7f, 0.7f, 2.7f, m4Translation(0.0f, 0.35f, 0.0f));
    const int segs = 12;
    const float y0 = 0.55f;
    for (int i = 0; i < segs; i++) {
        const float t0 = float(i) / float(segs), t1 = float(i + 1) / float(segs);
        const float y = lerpf(y0, height, (t0 + t1) / 2.0f);
        const float len = (height - y0) / float(segs);
        const float r0 = lerpf(0.7f, 0.24f, t0), r1 = lerpf(0.7f, 0.24f, t1);
        pm.get(i % 2 == 0 ? m.paintWhite : m.paintOrange).addCylinder(r0, r1, len, 20, m4Translation(0.0f, y, 0.0f), false);
    }
    for (float y : {height * 0.33f, height * 0.66f, height - 0.2f}) {
        pm.get(m.rawSteel).addCylinder(lerpf(0.7f, 0.24f, (y - y0) / (height - y0)) + 0.12f, 0.2f, 0.14f, 18,
                                       m4Translation(0.0f, y, 0.0f));
    }
    pm.get(m.rawSteel).addCylinder(0.11f, 0.045f, 5.5f, 10, m4Translation(0.0f, height + 2.75f, 0.0f));
    pm.get(m.lampRed).addSphere(0.24f, 12, 8, m4Translation(0.0f, height + 5.5f, 0.0f));
    pm.get(m.rawSteel).addCylinder(0.05f, 0.02f, 2.0f, 8, m4Translation(0.0f, height + 6.8f, 0.0f));
    const float baseY = std::max(terrainHeight(x, z), 0.0f);
    pm.finish(parent, {x, baseY, z}, "mast-");
    return {x, baseY + height + 5.5f, z};
}

std::vector<Vec3> buildLightningProtection(Node* parent, MeridianMaterials& m) {
    std::vector<Vec3> tops;
    const float masts[3][3] = {{-78.0f, -42.0f, 103.0f}, {82.0f, -48.0f, 107.0f}, {2.0f, -138.0f, 101.0f}};
    for (const auto& mst : masts) {
        tops.push_back(buildLightningMast(parent, m, mst[0], mst[1], mst[2]));
    }
    // Catenary conductors between mast tips and the tower roof.
    PartMap pm;
    const Vec3 towerTop{-23.0f, 98.2f, 4.0f};
    for (int i = 0; i < 3; i++) {
        const Vec3 a = tops[size_t(i)];
        const Vec3 b = tops[size_t((i + 2) % 3)];
        pm.get(m.darkTrim).add(tubeGeometry(catenary(a, b, 9.0f, 28), 0.055f, 6));
        pm.get(m.darkTrim).add(tubeGeometry(catenary(a, towerTop, 3.2f, 22), 0.05f, 6));
    }
    pm.finish(parent, {0.0f, 0.0f, 0.0f}, "overhead-");
    return tops;
}

} // namespace

LightningProtection::LightningProtection(MeridianMaterials& m) : Object("lightning-protection") {
    buildLightningProtection(this, m);
}

} // namespace game
