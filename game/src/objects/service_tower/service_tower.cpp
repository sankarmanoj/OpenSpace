// Long Ascent — Meridian umbilical service tower.
#include "game/objects/service_tower/service_tower.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "game/common/part_map.hpp"
#include "game/core/world_constants.hpp"
#include "game/scenes/meridian/materials/materials.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"
#include "scenes/meridian/common.hpp"

namespace game {

using namespace pookoo;
using namespace meridian;

namespace {

constexpr float TOWER_CENTER_X = -23.0f;
constexpr float TOWER_CENTER_Z = 4.0f;

struct TrussOpts {
    float height = 1.2f;
    float width = 1.2f;
    int bays = 6;
    float chord = 0.18f;
    float brace = 0.11f;
};

void addTruss(PartMap& pm, Material* mat, const Vec3& a, const Vec3& b, const TrussOpts& o = TrussOpts{}) {
    const Vec3 dir = v3Normalize(v3Sub(b, a));
    Vec3 side = v3Normalize(v3Cross(dir, {0.0f, 1.0f, 0.0f}));
    if (!std::isfinite(side.x) || v3Len(side) < 0.1f) side = {1.0f, 0.0f, 0.0f};
    const Vec3 up = v3Normalize(v3Cross(side, dir));
    const float hw = o.width / 2.0f, hh = o.height / 2.0f;
    struct Corners { Vec3 tl, tr, bl, br; };
    const auto corners = [&](float t) {
        const Vec3 c = v3Add(a, v3Scale(v3Sub(b, a), t));
        Corners out;
        out.tl = v3Add(v3Add(c, v3Scale(side, -hw)), v3Scale(up, hh));
        out.tr = v3Add(v3Add(c, v3Scale(side, hw)), v3Scale(up, hh));
        out.bl = v3Add(v3Add(c, v3Scale(side, -hw)), v3Scale(up, -hh));
        out.br = v3Add(v3Add(c, v3Scale(side, hw)), v3Scale(up, -hh));
        return out;
    };
    MeshBuilder& g = pm.get(mat);
    const Corners c0 = corners(0.0f), c1 = corners(1.0f);
    g.addBeam(c0.tl, c1.tl, o.chord, o.chord);
    g.addBeam(c0.tr, c1.tr, o.chord, o.chord);
    g.addBeam(c0.bl, c1.bl, o.chord, o.chord);
    g.addBeam(c0.br, c1.br, o.chord, o.chord);
    for (int i = 0; i <= o.bays; i++) {
        const Corners c = corners(float(i) / float(o.bays));
        g.addBeam(c.tl, c.bl, o.brace, o.brace);
        g.addBeam(c.tr, c.br, o.brace, o.brace);
        g.addBeam(c.tl, c.tr, o.brace, o.brace);
        g.addBeam(c.bl, c.br, o.brace, o.brace);
        if (i < o.bays) {
            const Corners n = corners(float(i + 1) / float(o.bays));
            g.addBeam(c.bl, n.tl, o.brace, o.brace);
            g.addBeam(c.br, n.tr, o.brace, o.brace);
            g.addBeam(c.tl, n.bl, o.brace, o.brace);
        }
    }
}

float buildTower(Node* parent, MeridianMaterials& m) {
    PartMap pm;
    const float H = 3.7f;              // half footprint
    const float baseY = PAD_TOP, topY = 97.2f;
    const float spacing = 5.5f;
    Material* TR = m.gantryGray;
    Material* TS = m.towerSteel;
    Material* TD = m.towerDark;
    Material* RS = m.rawSteel;
    Material* HY = m.hazardYellow;
    const auto T = [](float x, float y, float z) { return m4Translation(x, y, z); };

    // Concrete footings and base ring.
    for (float sx : {-1.0f, 1.0f}) {
        for (float sz : {-1.0f, 1.0f}) {
            pm.get(m.padWalls).addBox(1.55f, 0.65f, 1.55f, T(sx * H, baseY + 0.32f, sz * H));
            pm.get(TS).addBox(0.96f, 0.55f, 0.96f, T(sx * H, baseY + 0.8f, sz * H));
        }
    }

    // Corner columns.
    for (float sx : {-1.0f, 1.0f}) {
        for (float sz : {-1.0f, 1.0f}) {
            pm.get(TR).addBox(0.66f, topY - baseY, 0.66f, T(sx * H, (baseY + topY) / 2.0f, sz * H));
        }
    }
    const int levels = int(std::round((topY - baseY) / spacing));
    for (int k = 0; k <= levels; k++) {
        const float y = baseY + float(k) * spacing;
        // Ring beams.
        pm.get(TR).addBeam({-H, y, H}, {H, y, H}, 0.28f, 0.28f);
        pm.get(TR).addBeam({-H, y, -H}, {H, y, -H}, 0.28f, 0.28f);
        pm.get(TR).addBeam({H, y, -H}, {H, y, H}, 0.28f, 0.28f);
        pm.get(TR).addBeam({-H, y, -H}, {-H, y, H}, 0.28f, 0.28f);
        if (k < levels) {
            const float yn = baseY + float(k + 1) * spacing;
            for (float s : {-1.0f, 1.0f}) {
                pm.get(TR).addBeam({-H, y, s * H}, {H, yn, s * H}, 0.2f, 0.2f);
                pm.get(TR).addBeam({H, y, s * H}, {-H, yn, s * H}, 0.2f, 0.2f);
                pm.get(TR).addBeam({s * H, y, -H}, {s * H, yn, H}, 0.2f, 0.2f);
                pm.get(TR).addBeam({s * H, y, H}, {s * H, yn, -H}, 0.2f, 0.2f);
            }
        }
    }

    // Elevator shaft and service platforms.
    pm.get(m.buildingGray).addBox(1.95f, 88.0f, 2.2f, T(1.55f, baseY + 44.0f, -1.55f));
    for (float y = baseY + 3.0f; y < 93.0f; y += 8.5f) {
        pm.get(TD).addBox(2.12f, 0.22f, 2.36f, T(1.55f, y, -1.55f));
    }
    for (float y : {25.5f, 39.0f, 52.5f, 65.5f, 78.5f, 92.5f}) {
        pm.get(TD).addBox(8.25f, 0.16f, 8.25f, T(0.0f, y, 0.0f));
        pm.get(HY).addBox(8.28f, 0.08f, 8.28f, T(0.0f, y + 0.11f, 0.0f));
        // Perimeter railings at deck level.
        for (float s : {-1.0f, 1.0f}) {
            const float yy = y + 1.12f;
            pm.get(TS).addBeam({-4.08f, yy, s * 4.08f}, {4.08f, yy, s * 4.08f}, 0.075f, 0.075f);
            pm.get(TS).addBeam({s * 4.08f, yy, -4.08f}, {s * 4.08f, yy, 4.08f}, 0.075f, 0.075f);
            pm.get(TS).addBeam({-4.08f, yy - 0.48f, s * 4.08f}, {4.08f, yy - 0.48f, s * 4.08f}, 0.045f, 0.045f);
            pm.get(TS).addBeam({s * 4.08f, yy - 0.48f, -4.08f}, {s * 4.08f, yy - 0.48f, 4.08f}, 0.045f, 0.045f);
            for (int i = 0; i <= 3; i++) {
                const float p = -4.08f + float(i) * 2.72f;
                pm.get(TS).addBox(0.07f, 1.1f, 0.07f, T(p, y + 0.65f, s * 4.08f));
                pm.get(TS).addBox(0.07f, 1.1f, 0.07f, T(s * 4.08f, y + 0.65f, p));
            }
        }
    }

    // Floodlight banks on the camera-facing and rocket-facing faces.
    for (float y : {27.2f, 53.0f, 79.6f, 91.8f}) {
        for (float lx : {-2.4f, -0.8f, 0.8f, 2.4f}) {
            const float z = 4.22f;
            pm.get(TD).addBox(0.92f, 0.55f, 0.36f, T(lx, y, z));
            pm.get(y > 88.0f ? m.lampWhite : m.lampWarm).addBox(0.74f, 0.38f, 0.12f, T(lx, y, z + 0.18f));
            pm.get(TS).addBeam({lx, y - 0.55f, 4.0f}, {lx, y - 0.95f, 3.7f}, 0.1f, 0.1f);
        }
        // Rocket-facing banks sit on the +X face.
        for (float lz : {-2.5f, -1.0f, 0.5f, 2.0f}) {
            const float x = 4.2f;
            pm.get(TD).addBox(0.36f, 0.55f, 0.92f, T(x, y, lz));
            pm.get(y > 88.0f ? m.lampWhite : m.lampWarm).addBox(0.12f, 0.38f, 0.74f, T(x + 0.18f, y, lz));
            pm.get(TS).addBeam({4.0f, y - 0.55f, lz}, {3.7f, y - 0.95f, lz}, 0.1f, 0.1f);
        }
    }

    // Swing arms to the boosters, upper stage and crew access room.
    struct ArmData { float y; float endX; int kind; }; // 0 booster, 1 core, 2 room
    const ArmData armData[] = {
        {31.5f, -6.93f, 0}, {46.5f, -6.93f, 0}, {66.0f, -2.63f, 1}, {74.8f, -2.68f, 2},
    };
    for (const ArmData& arm : armData) {
        const Vec3 start{H, arm.y, -4.0f};                     // local (tower centre z=+4 world)
        const float endXLocal = arm.endX + 23.0f;              // tower node sits at world x=-23
        const Vec3 end{endXLocal, arm.y, -4.0f};
        // Local z of the rocket axis is -4 because the tower node is at world z=4.
        TrussOpts opts;
        opts.height = arm.kind == 2 ? 1.5f : 1.15f;
        opts.width = 1.25f;
        opts.bays = 7;
        opts.chord = 0.16f;
        opts.brace = 0.1f;
        addTruss(pm, TS, start, end, opts);
        // End coupling / clean room.
        const float ex = endXLocal;
        if (arm.kind == 2) {
            pm.get(m.buildingWhite).addBox(3.0f, 2.65f, 3.0f, T(ex - 1.3f, arm.y, -4.0f));
            pm.get(m.buildingWhite).addBox(2.25f, 0.14f, 2.25f, T(ex - 1.3f, arm.y + 1.42f, -4.0f));
            pm.get(m.glassDark).addBox(1.55f, 0.62f, 0.06f, T(ex - 1.3f, arm.y + 0.55f, -2.47f));
            pm.get(TD).addBox(2.0f, 2.0f, 0.2f, T(ex + 0.2f, arm.y + 0.1f, -4.0f));
            pm.get(m.lampWhite).addBox(0.35f, 0.16f, 0.5f, T(ex - 1.3f, arm.y + 1.55f, -3.0f));
            pm.get(HY).addBeam({start.x - 0.1f, arm.y + 1.0f, -5.0f}, {ex - 2.8f, arm.y + 1.0f, -5.0f}, 0.14f, 0.14f);
        } else {
            pm.get(TD).addBox(0.9f, 1.25f, 1.45f, T(ex + 0.12f, arm.y, -4.0f));
            pm.get(HY).addBox(0.24f, 0.9f, 1.1f, T(ex - 0.42f, arm.y, -4.0f));
        }
        // Flexible hoses drooping from the arm tip toward the rocket.
        const float surfaceX = (arm.kind == 0 ? 2.9f : 2.58f) + 23.0f;
        if (arm.kind != 2) {
            for (float zoff : {-0.38f, 0.32f}) {
                const std::vector<Vec3> tips = {
                    {ex - 0.6f, arm.y - 0.55f, -4.0f + zoff},
                    {lerpf(ex - 0.6f, surfaceX, 0.35f), arm.y - 1.8f, -4.0f + zoff * 0.8f},
                    {surfaceX + 0.25f, arm.y - 2.9f, -4.0f + zoff * 0.55f},
                    {surfaceX, arm.y - 4.3f, -4.0f + zoff * 0.45f},
                };
                pm.get(m.darkTrim).add(tubeGeometry(tips, 0.075f, 10));
            }
        }
    }

    // Hammerhead crane.
    const float craneY = topY + 1.4f;
    pm.get(TR).addBox(4.2f, 0.8f, 4.2f, T(0.0f, topY + 0.35f, 0.0f));
    pm.get(m.buildingGray).addBox(2.1f, 1.8f, 2.1f, T(1.5f, craneY + 0.5f, 0.0f));
    pm.get(m.glassDark).addBox(1.6f, 0.7f, 0.08f, T(1.5f, craneY + 0.65f, 1.06f));
    TrussOpts craneOpts;
    craneOpts.height = 1.3f; craneOpts.width = 1.4f; craneOpts.bays = 9; craneOpts.chord = 0.17f; craneOpts.brace = 0.1f;
    addTruss(pm, HY, {2.5f, craneY + 0.4f, 0.0f}, {17.5f, craneY + 0.4f, 0.0f}, craneOpts);
    // Counter-jib and counterweight.
    pm.get(HY).addBeam({-1.8f, craneY + 0.4f, 0.0f}, {-7.5f, craneY + 0.4f, 0.0f}, 0.45f, 1.1f);
    pm.get(m.towerDark).addBox(2.4f, 2.0f, 2.4f, T(-8.4f, craneY - 0.45f, 0.0f));
    // Hoist cable and hook block.
    const float hoistX = 14.5f;
    pm.get(m.darkTrim).addCylinder(0.055f, 0.055f, 18.0f, 8, T(hoistX, craneY - 8.6f, 0.38f));
    pm.get(m.darkTrim).addCylinder(0.045f, 0.045f, 17.0f, 8, T(hoistX - 0.42f, craneY - 8.1f, 0.38f));
    pm.get(HY).addBox(0.85f, 0.7f, 0.55f, T(hoistX, craneY - 17.9f, 0.38f));
    pm.get(m.darkTrim).addCylinder(0.28f, 0.2f, 0.55f, 12, T(hoistX, craneY - 18.55f, 0.38f));

    // Rooftop lightning rod / antenna mast and an anemometer.
    pm.get(RS).addCylinder(0.22f, 0.09f, 17.0f, 12, T(-2.4f, topY + 8.5f, 2.6f));
    pm.get(m.lampRed).addSphere(0.24f, 12, 8, T(-2.4f, topY + 17.15f, 2.6f));
    pm.get(RS).addCylinder(0.06f, 0.04f, 7.0f, 8, T(2.8f, topY + 3.5f, -2.6f));
    pm.get(m.lampRed).addSphere(0.17f, 10, 8, T(2.8f, topY + 7.1f, -2.6f));

    pm.finish(parent, {TOWER_CENTER_X, 0.0f, TOWER_CENTER_Z}, "tower-");
    return topY + 17.0f;
}

void buildTowerSign(Node* parent, MeridianMaterials& m) {
    // Tower sign and small technical plaques.
    LightSignOptions padSignOpts;
    padSignOpts.width = 512; padSignOpts.height = 192; padSignOpts.fill = "#ffb45f"; padSignOpts.tracking = 6.0f;
    TextureAsset* padSign = lightSignTexture("PAD 01", padSignOpts);
    parent->add(worldSign(padSign, {-23.0f, 20.8f, 8.36f}, {3.5f, 0.0f, 0.0f}, {0.0f, 1.32f, 0.0f}, 2.4f, "tower-pad-sign"));
    PartMap signFrame;
    signFrame.get(m.towerDark).addBox(3.9f, 1.65f, 0.24f, m4Translation(-23.0f, 20.8f, 8.18f));
    signFrame.get(m.towerSteel).addBeam({-24.7f, 21.6f, 8.2f}, {-24.7f, 24.0f, 7.0f}, 0.15f, 0.15f);
    signFrame.get(m.towerSteel).addBeam({-21.3f, 21.6f, 8.2f}, {-21.3f, 24.0f, 7.0f}, 0.15f, 0.15f);
    signFrame.finish(parent, {0.0f, 0.0f, 0.0f}, "tower-sign-frame-");
}

} // namespace

ServiceTower::ServiceTower(MeridianMaterials& m) : Object("service-tower") {
    buildTower(this, m);
    buildTowerSign(this, m);
}

} // namespace game
