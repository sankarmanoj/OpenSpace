// Long Ascent — Meridian deluge water tower.
#include "game/objects/water_tower/water_tower.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "game/common/part_map.hpp"
#include "game/scenes/meridian/materials/materials.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"
#include "scenes/meridian/common.hpp"

namespace game {

using namespace pookoo;
using namespace meridian;

namespace {

void buildWaterTower(Node* parent, MeridianMaterials& m) {
    PartMap pm;
    const float radius = 7.2f, cy = 39.5f;
    const float legBaseR = 6.2f, legTopR = 4.2f;
    const float yJoin = cy - std::sqrt(radius * radius - legTopR * legTopR);
    pm.get(m.tankWhite2).addSphere(radius, 64, 40, m4Translation(0.0f, cy, 0.0f));
    pm.get(m.tankBlue2).addCylinder(radius + 0.035f, radius + 0.035f, 1.35f, 64, m4Translation(0.0f, cy + 0.25f, 0.0f), false);
    pm.get(m.tankOrange).addCylinder(radius * 0.985f, radius * 0.985f, 0.32f, 64, m4Translation(0.0f, cy + 1.35f, 0.0f), false);
    pm.get(m.rawSteel).addCylinder(radius + 0.18f, radius + 0.18f, 0.14f, 64, m4Translation(0.0f, cy - 1.7f, 0.0f), false);
    for (float f : {0.3f, 0.62f, 0.88f}) {
        bool hasPrev = false;
        Vec3 prev;
        for (int i = 0; i < 6; i++) {
            const float a = float(i) * TAU / 6.0f;
            const float r = lerpf(legBaseR, legTopR, f);
            const float y = lerpf(0.3f, yJoin, f);
            const Vec3 p{std::cos(a) * r, y, std::sin(a) * r};
            if (hasPrev) pm.get(m.rawSteel).addBeam(prev, p, 0.22f, 0.22f);
            prev = p;
            hasPrev = true;
        }
    }
    for (int i = 0; i < 6; i++) {
        const float a = float(i) * TAU / 6.0f;
        const float c = std::cos(a), s = std::sin(a);
        pm.get(m.tankWhite2).addStrut({c * legBaseR, 0.3f, s * legBaseR}, {c * legTopR, yJoin, s * legTopR}, 0.36f, 16);
        pm.get(m.towerDark).addBox(1.25f, 0.5f, 1.25f, m4Translation(c * legBaseR, 0.25f, s * legBaseR));
        pm.get(m.rawSteel).addBeam({c * legBaseR * 0.92f, 0.6f, s * legBaseR * 0.92f},
            {std::cos(a + 1.05f) * 5.2f, 22.0f, std::sin(a + 1.05f) * 5.2f}, 0.14f, 0.14f);
    }
    // Riser, ladder and top finial.
    pm.get(m.pipeInsulation).addCylinder(0.8f, 0.8f, 32.0f, 24, m4Translation(0.0f, 16.2f, 0.0f));
    for (int i = 0; i < 6; i++) {
        const float a = -0.6f;
        const float c = std::cos(a), s = std::sin(a);
        const float r = 2.0f;
        pm.get(m.towerSteel).addBox(0.12f, 33.0f, 0.12f, m4Translation(c * r, 17.0f, s * r));
        pm.get(m.towerSteel).addBox(0.12f, 33.0f, 0.12f, m4Translation(c * r + 0.7f, 17.0f, s * r + 0.6f));
        for (float y = 2.0f; y < 33.0f; y += 2.2f) {
            pm.get(m.towerSteel).addBox(0.72f, 0.07f, 0.07f, m4Translation(c * r + 0.35f, y, s * r + 0.3f));
        }
    }
    pm.get(m.darkTrim).addCylinder(0.5f, 0.4f, 1.2f, 18, m4Translation(0.0f, cy + radius + 0.45f, 0.0f));
    pm.get(m.rawSteel).addCylinder(0.09f, 0.045f, 8.0f, 10, m4Translation(0.0f, cy + radius + 4.3f, 0.0f));
    pm.get(m.lampRed).addSphere(0.26f, 12, 8, m4Translation(0.0f, cy + radius + 8.35f, 0.0f));

    pm.finish(parent, {96.0f, 0.04f, 40.0f}, "water-tower-");
    // Facility sign on the legs facing the pad.
    LightSignOptions signOpts;
    signOpts.width = 512; signOpts.height = 224; signOpts.fill = "#bfe3ff"; signOpts.tracking = 6.0f;
    TextureAsset* signTex = lightSignTexture("H2O", signOpts);
    parent->add(worldSign(signTex, {96.0f, 5.0f, 46.4f}, {4.0f, 0.0f, 0.0f}, {0.0f, 1.9f, 0.0f}, 1.2f, "water-tower-sign"));
    PartMap pmSign;
    pmSign.get(m.towerDark).addBox(4.3f, 2.15f, 0.24f, m4Translation(96.0f, 5.0f, 46.24f));
    for (float sx : {-1.9f, 1.9f}) {
        pmSign.get(m.towerSteel).addBox(0.14f, 4.0f, 0.14f, m4Translation(96.0f + sx, 2.6f, 46.2f));
    }
    pmSign.finish(parent, {0.0f, 0.0f, 0.0f}, "water-tower-sign-frame-");
}

} // namespace

WaterTower::WaterTower(MeridianMaterials& m) : Object("water-tower") {
    buildWaterTower(this, m);
}

} // namespace game
