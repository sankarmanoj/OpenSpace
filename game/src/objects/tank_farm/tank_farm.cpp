// Long Ascent — Meridian propellant tank farm.
#include "game/objects/tank_farm/tank_farm.hpp"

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

struct TankOpts {
    float x = 0.0f, z = 0.0f, radius = 7.0f;
    Material* bandMat = nullptr;
    std::string label;
    std::string signColor = "#ffffff";
};

void buildTank(Node* parent, MeridianMaterials& m, const TankOpts& o) {
    PartMap pm;
    const float radius = o.radius;
    const float cy = radius + 9.6f;
    const float legR = radius * 0.72f;
    const float yJoin = cy - std::sqrt(std::max(radius * radius - legR * legR, 0.0f));
    Material* tankMat = o.label == "LOX" ? m.tankWhite2 : m.tankBlue2;
    pm.get(tankMat).addSphere(radius, 60, 38, m4Translation(0.0f, cy, 0.0f));
    // Painted bands and an equatorial walkway.
    pm.get(o.bandMat).addCylinder(radius + 0.035f, radius + 0.035f, radius * 0.22f, 64, m4Translation(0.0f, cy + radius * 0.12f, 0.0f), false);
    pm.get(m.rawSteel).addCylinder(radius + 0.16f, radius + 0.16f, 0.14f, 64, m4Translation(0.0f, cy - radius * 0.18f, 0.0f), false);
    pm.get(m.rawSteel).addCylinder(radius * 0.82f, radius * 0.82f, 0.08f, 48, m4Translation(0.0f, cy - radius * 0.18f - 0.55f, 0.0f), false);
    // Six support legs with footings, ring braces and diagonals.
    struct Leg { Vec3 bottom, top; };
    std::vector<Leg> legs;
    for (int i = 0; i < 6; i++) {
        const float a = float(i) * TAU / 6.0f + PI / 6.0f;
        const float c = std::cos(a), s = std::sin(a);
        const Vec3 bottom{c * legR, 0.25f, s * legR};
        const Vec3 top{c * legR, yJoin - 0.2f, s * legR};
        legs.push_back({bottom, top});
        pm.get(m.tankWhite2).addStrut(bottom, top, 0.34f, 16);
        pm.get(m.towerDark).addBox(1.2f, 0.45f, 1.2f, m4Translation(bottom.x, 0.22f, bottom.z));
    }
    for (float f : {0.42f, 0.74f}) {
        for (int i = 0; i < 6; i++) {
            const Leg& a = legs[size_t(i)];
            const Leg& b = legs[size_t((i + 1) % 6)];
            pm.get(m.rawSteel).addBeam(v3Lerp(a.bottom, a.top, f), v3Lerp(b.bottom, b.top, f), 0.18f, 0.18f);
        }
    }
    for (int i = 0; i < 6; i++) {
        const Leg& a = legs[size_t(i)];
        const Leg& b = legs[size_t((i + 1) % 6)];
        pm.get(m.rawSteel).addBeam(v3Lerp(a.bottom, a.top, 0.1f), v3Lerp(b.bottom, b.top, 0.45f), 0.12f, 0.12f);
    }
    // Top vent and a feed line to the ground.
    pm.get(m.darkTrim).addCylinder(0.38f, 0.3f, 1.0f, 16, m4Translation(0.0f, cy + radius + 0.45f, 0.0f));
    pm.get(m.darkTrim).addCylinder(0.65f, 0.65f, 0.2f, 20, m4Translation(0.0f, cy + radius + 0.12f, 0.0f));
    pm.get(m.rawSteel).add(tubeGeometry({
        {0.0f, cy + radius * 0.2f, radius + 0.1f},
        {0.0f, cy - radius * 1.05f, radius + 0.3f},
        {0.0f, cy - radius * 1.9f, radius + 0.5f},
        {0.0f, 4.4f, radius + 0.5f},
        {0.0f, 3.8f, radius * 0.62f},
        {0.0f, 2.2f, radius * 0.2f},
        {0.0f, 0.15f, radius * 0.2f},
    }, 0.2f, 14));
    // Weather cover and roof rail around the top walkway.
    for (int i = 0; i < 12; i++) {
        const float a = float(i) * TAU / 12.0f;
        const float rr = radius + 0.16f;
        pm.get(m.hazardYellow).addBox(0.08f, 0.9f, 0.08f,
            m4Translation(std::cos(a) * rr, cy - radius * 0.18f + 0.5f, std::sin(a) * rr));
    }

    const Vec3 base{o.x, 0.04f, o.z};
    pm.finish(parent, base, "tank-" + o.label + "-");

    // Sign fixed to a small frame in front of the legs.
    const float zSign = radius * 0.86f + 0.15f;
    PartMap pmSign;
    pmSign.get(m.towerDark).addBox(4.2f, 2.1f, 0.22f, m4Translation(0.0f, 4.3f, zSign - 0.14f));
    for (float sx : {-1.9f, 1.9f}) {
        pmSign.get(m.towerSteel).addBox(0.14f, 3.6f, 0.14f, m4Translation(sx, 2.4f, zSign - 0.2f));
    }
    pmSign.finish(parent, base, "tank-sign-frame-" + o.label + "-");
    LightSignOptions signOpts;
    signOpts.width = 512; signOpts.height = 224; signOpts.fill = o.signColor; signOpts.tracking = 6.0f;
    TextureAsset* signTex = lightSignTexture(o.label, signOpts);
    parent->add(worldSign(signTex, {o.x, 4.3f, o.z + zSign}, {4.0f, 0.0f, 0.0f}, {0.0f, 1.9f, 0.0f},
                         1.25f, "tank-sign-" + o.label));
}

void buildTankFarm(Node* parent, MeridianMaterials& m) {
    TankOpts lox;
    lox.x = 68.0f; lox.z = -8.0f; lox.radius = 7.0f; lox.bandMat = m.tankBlue2;
    lox.label = "LOX"; lox.signColor = "#b9e2ff";
    buildTank(parent, m, lox);
    TankOpts ch4;
    ch4.x = 85.0f; ch4.z = 7.0f; ch4.radius = 7.5f; ch4.bandMat = m.tankOrange;
    ch4.label = "CH4"; ch4.signColor = "#ffc08c";
    buildTank(parent, m, ch4);
}

} // namespace

TankFarm::TankFarm(MeridianMaterials& m) : Object("tank-farm") {
    buildTankFarm(this, m);
}

} // namespace game
