// Long Ascent — procedurally built Long Ascent 07 launch vehicle.
#include "game/objects/rocket/rocket.hpp"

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
#include "scenes/meridian/textures/textures.hpp"

namespace game {

using namespace pookoo;
using namespace meridian;

namespace {

constexpr float VIEW_THETA = 1.24f;

std::vector<Vec2> ringProfile(float radius, float y0, float y1, int steps = 8, float bulge = 0.0f) {
    std::vector<Vec2> pts;
    for (int i = 0; i <= steps; i++) {
        const float t = float(i) / float(steps);
        pts.push_back({radius + std::sin(t * PI) * bulge, lerpf(y0, y1, t)});
    }
    return pts;
}

std::vector<Vec2> ogiveProfile(float radius, float y0, float y1, float tipRadius = 0.035f, int steps = 18) {
    std::vector<Vec2> pts;
    for (int i = 0; i <= steps; i++) {
        const float t = float(i) / float(steps);
        const float r = tipRadius + (radius - tipRadius) * std::sqrt(std::max(0.0f, 1.0f - t * t));
        pts.push_back({r, lerpf(y0, y1, t)});
    }
    return pts;
}

void nozzleProfiles(float topY, float length, float exitR, float throatR, int steps,
                    std::vector<Vec2>& outer, std::vector<Vec2>& inner) {
    const float yExit = topY - length;
    for (int i = 0; i <= steps; i++) {
        const float s = float(i) / float(steps);
        const float r = throatR + (exitR - throatR) * std::pow(1.0f - s, 1.32f);
        outer.push_back({r, yExit + s * length});
    }
    for (int i = int(outer.size()) - 1; i >= 0; i--) {
        const float r = outer[size_t(i)].x, y = outer[size_t(i)].y;
        inner.push_back({r * 0.93f, y - (y - yExit) * 0.025f + 0.05f});
    }
}

void addNozzle(PartMap& pm, float x, float z, float topY, float length, float exitR, float throatR,
               Material* nozzleMat, Material* innerMat, int segs = 36) {
    std::vector<Vec2> outer, inner;
    nozzleProfiles(topY, length, exitR, throatR, 10, outer, inner);
    const Mat4 place = m4Translation(x, 0.0f, z);
    pm.get(nozzleMat).add(latheGeometry(outer, segs), place);
    pm.get(innerMat ? innerMat : nozzleMat).add(latheGeometry(inner, segs), place);
}

void placeOnCylinder(PartMap& pm, Material* mat, float w, float h, float d, float radius, float theta, float y) {
    const float c = std::cos(theta), s = std::sin(theta);
    const Mat4 mtx = m4Mul(
        m4Translation(c * radius, y, s * radius),
        m4RotationY(PI / 2.0f - theta));
    pm.get(mat).add(boxGeometry(w, h, d), mtx);
}

void addRaceway(PartMap& pm, Material* mat, Material* bracketMat, float radius, float theta,
                float y0, float y1, float segH = 1.45f, float gap = 0.08f) {
    const int count = int(std::floor((y1 - y0) / (segH + gap)));
    for (int i = 0; i < count; i++) {
        const float y = y0 + float(i) * (segH + gap) + segH / 2.0f;
        placeOnCylinder(pm, mat, 0.32f, segH, 0.16f, radius + 0.09f, theta, y);
        if (i % 3 == 0) {
            placeOnCylinder(pm, bracketMat, 0.58f, 0.11f, 0.3f, radius + 0.11f, theta, y - segH * 0.5f);
        }
    }
}

RocketHandles buildRocket(Node* root, MeridianMaterials& m) {
    // Stage reference heights above the vehicle base.
    const float CORE_REF_Y = 27.0f;
    const float UPPER_REF_Y = 61.0f;
    const float BOOSTER_REF_Y = 24.0f;
    const float CORE_EXIT_Y = -3.8f;
    const float BOOSTER_EXIT_Y = -3.3f;
    const float UPPER_EXIT_Y = 47.0f;

    Material* W = m.paintWhite;
    Material* CR = m.paintCream;
    Material* OR = m.paintOrange;
    Material* NV = m.paintNavy;
    Material* CORE = m.coreOrange;
    Material* SEAM = m.coreSeam;
    Material* CO = m.composite;
    Material* DS = m.darkSteel;
    Material* RS = m.rawSteel;
    Material* NZ = m.nozzle;
    const auto T = [](float x, float y, float z) { return m4Translation(x, y, z); };

    const auto markDynamic = [](const std::vector<Mesh*>& meshes) {
        for (Mesh* mesh : meshes) mesh->dynamic = true;
    };

    // Additive exhaust cone. The geometry starts at the nozzle and extends down
    // local -Y; the node is scaled each frame by throttle, density and altitude.
    const auto makeFlame = [&](const std::string& name, float outerR, float outerL, float hotR, float hotL) {
        Node* node = new Node(name);
        const std::vector<Vec2> outerProfile = {
            {outerR * 0.92f, 0.0f}, {outerR * 1.26f, -outerL * 0.13f}, {outerR * 1.52f, -outerL * 0.38f},
            {outerR * 1.25f, -outerL * 0.70f}, {outerR * 0.32f, -outerL * 0.93f}, {0.05f, -outerL},
        };
        const std::vector<Vec2> hotProfile = {
            {hotR * 0.86f, 0.0f}, {hotR * 1.12f, -hotL * 0.18f}, {hotR * 1.02f, -hotL * 0.48f},
            {hotR * 0.52f, -hotL * 0.78f}, {0.04f, -hotL},
        };
        Mesh* outer = new Mesh(new Geometry(latheGeometry(outerProfile, 32)), m.flameOuter, name + "-outer", false, false, true);
        Mesh* hot = new Mesh(new Geometry(latheGeometry(hotProfile, 24)), m.flameHot, name + "-hot", false, false, true);
        // The flame node starts hidden; the two meshes stay enabled so flight code that
        // only toggles the node handle still lights the exhaust.
        node->add(outer);
        node->add(hot);
        node->visible = false;
        return node;
    };

    // -------------------------------------------------------------------------
    // Core stage: engine bay, orange tank, interstage and grid fins.
    // -------------------------------------------------------------------------
    Node* coreNode = new Node("rocket-core");
    coreNode->position = {0.0f, CORE_REF_Y, 0.0f};
    root->add(coreNode);
    PartMap core;

    const std::vector<Vec2> bay = {{2.28f, 0.0f}, {2.42f, 0.55f}, {2.56f, 1.7f}, {2.62f, 3.0f}, {2.62f, 4.4f}};
    core.get(m.engineBay).add(latheGeometry(bay, 96, true));
    core.get(DS).addCylinder(2.32f, 2.32f, 0.2f, 72, T(0.0f, 0.12f, 0.0f), true);
    core.get(CORE).addCylinder(2.6f, 2.6f, 42.4f, 96, T(0.0f, 25.6f, 0.0f), false);
    core.get(CO).addCylinder(2.63f, 2.63f, 5.0f, 96, T(0.0f, 49.3f, 0.0f), false);
    core.get(RS).addCylinder(2.635f, 2.635f, 0.16f, 96, T(0.0f, 46.88f, 0.0f), false);
    core.get(RS).addCylinder(2.635f, 2.635f, 0.12f, 96, T(0.0f, 51.74f, 0.0f), false);
    // A solid top plate closes the interstage once the upper stage has left.
    core.get(DS).addCylinder(2.58f, 2.58f, 0.10f, 96, T(0.0f, 51.76f, 0.0f), true);

    // Black/white roll-pattern blocks at the top of the orange core.
    core.get(W).addCylinder(2.608f, 2.608f, 0.42f, 96, T(0.0f, 45.18f, 0.0f), false);
    core.get(CO).addCylinder(2.608f, 2.608f, 1.05f, 96, T(0.0f, 45.93f, 0.0f), false);

    // Weld seams and subtle raised rings on the orange core tank.
    for (float y : {10.4f, 18.4f, 26.4f, 34.4f, 42.2f}) {
        core.get(SEAM).addCylinder(2.607f, 2.607f, 0.075f, 96, T(0.0f, y, 0.0f), false);
    }
    core.get(SEAM).addCylinder(2.608f, 2.608f, 0.07f, 96, T(0.0f, 6.2f, 0.0f), false);

    // Conduit raceways on the camera side and the far-left flank.
    addRaceway(core, m.towerSteel, RS, 2.6f, 0.66f, 5.1f, 46.2f);
    addRaceway(core, m.towerSteel, RS, 2.6f, 2.28f, 5.1f, 46.2f, 1.9f, 0.08f);

    // Engine bay plumbing.
    for (float th : {0.9f, 1.8f, 4.1f, 5.1f}) {
        std::vector<Vec3> pts;
        for (int i = 0; i <= 12; i++) {
            const float t = float(i) / 12.0f;
            const float y = lerpf(0.2f, 4.3f, t);
            const float rr = 2.42f + std::sin(t * PI) * 0.16f;
            pts.push_back({std::cos(th) * rr, y, std::sin(th) * rr});
        }
        core.get(RS).add(tubeGeometry(pts, 0.075f, 8));
    }

    // Five core engines.
    std::vector<Vec2> coreEngines;
    coreEngines.push_back({0.0f, 0.0f});
    for (int k = 0; k < 4; k++) {
        const float a = PI / 4.0f + float(k) * PI / 2.0f;
        coreEngines.push_back({std::cos(a) * 1.38f, std::sin(a) * 1.38f});
    }
    for (const Vec2& e : coreEngines) {
        addNozzle(core, e.x, e.y, 0.95f, 4.75f, 0.63f, 0.235f, NZ, NZ, 40);
        core.get(m.engineDark).addCylinder(0.27f, 0.31f, 0.55f, 20, T(e.x, 0.85f, e.y), true);
    }

    // Folded grid fins into the interstage.
    for (float th : {0.36f, 1.86f, 3.36f, 4.86f}) {
        const float c = std::cos(th), s = std::sin(th), r = 3.1f;
        const Mat4 base = m4Mul(m4Translation(c * r, 50.55f, s * r), m4RotationY(PI / 2.0f - th));
        const auto fin = [&](float x, float y, float w, float h, float d = 0.1f) {
            core.get(RS).add(boxGeometry(w, h, d), m4Mul(base, T(x, y, 0.0f)));
        };
        fin(0.0f, 0.72f, 1.5f, 0.09f);
        fin(0.0f, -0.72f, 1.5f, 0.09f);
        fin(-0.71f, 0.0f, 0.09f, 1.45f);
        fin(0.71f, 0.0f, 0.09f, 1.45f);
        for (int i = -1; i <= 1; i++) {
            fin(float(i) * 0.34f, 0.0f, 0.055f, 1.36f, 0.12f);
            fin(float(i) * 0.36f, -0.01f, 1.35f, 0.055f, 0.1f);
        }
    }

    // Core hold-down lugs and base ring.
    for (const Vec2& lug : {Vec2{1.7f, 1.7f}, Vec2{-1.7f, 1.7f}, Vec2{1.7f, -1.7f}, Vec2{-1.7f, -1.7f}}) {
        core.get(DS).addBox(0.45f, 0.55f, 0.45f, T(lug.x, 0.85f, lug.y));
    }
    core.get(RS).addCylinder(2.64f, 2.64f, 0.18f, 96, T(0.0f, 4.45f, 0.0f), false);

    markDynamic(core.finish(coreNode, {0.0f, -CORE_REF_Y, 0.0f}, "rocket-core-"));

    // -------------------------------------------------------------------------
    // Upper stage: white tank, spacecraft, capsule, abort tower and vacuum engine.
    // -------------------------------------------------------------------------
    Node* upperNode = new Node("rocket-upper");
    upperNode->position = {0.0f, UPPER_REF_Y, 0.0f};
    root->add(upperNode);
    PartMap upper;

    upper.get(W).addCylinder(2.6f, 2.6f, 7.0f, 96, T(0.0f, 55.3f, 0.0f), false);
    upper.get(OR).addCylinder(2.607f, 2.607f, 1.35f, 96, T(0.0f, 52.72f, 0.0f), false);
    upper.get(NV).addCylinder(2.607f, 2.607f, 0.32f, 96, T(0.0f, 54.25f, 0.0f), false);
    upper.get(DS).addCylinder(2.607f, 2.607f, 0.2f, 96, T(0.0f, 58.7f, 0.0f), false);

    // Spacecraft adapter, service module, crew capsule and launch-abort tower.
    upper.get(CO).addCylinder(2.64f, 2.64f, 0.8f, 96, T(0.0f, 59.2f, 0.0f), false);
    upper.get(W).addCylinder(2.55f, 2.55f, 5.6f, 96, T(0.0f, 62.0f, 0.0f), false);
    upper.get(OR).addCylinder(2.557f, 2.557f, 0.16f, 96, T(0.0f, 59.52f, 0.0f), false);
    upper.get(CR).addCylinder(2.557f, 2.557f, 0.07f, 96, T(0.0f, 60.6f, 0.0f), false);
    upper.get(CO).addCylinder(2.557f, 2.557f, 0.38f, 96, T(0.0f, 64.53f, 0.0f), false);
    upper.get(DS).addCylinder(2.58f, 2.58f, 0.22f, 96, T(0.0f, 64.8f, 0.0f), false);

    const std::vector<Vec2> capsuleProfile = {
        {2.55f, 64.9f}, {2.50f, 65.3f}, {2.30f, 66.0f}, {2.02f, 66.8f}, {1.70f, 67.55f},
        {1.38f, 68.25f}, {1.08f, 68.85f}, {0.84f, 69.35f}, {0.68f, 69.75f}, {0.58f, 70.05f},
        {0.52f, 70.35f},
    };
    upper.get(W).add(latheGeometry(capsuleProfile, 96));
    upper.get(CO).addCylinder(2.558f, 2.558f, 0.42f, 96, T(0.0f, 65.12f, 0.0f), false);

    // Windows and a slim RCS pod on the camera-facing side of the capsule.
    for (float th : {VIEW_THETA - 0.2f, VIEW_THETA + 0.2f}) {
        placeOnCylinder(upper, m.glassDark, 0.30f, 0.24f, 0.07f, 2.205f, th, 66.28f);
    }
    placeOnCylinder(upper, DS, 0.22f, 0.34f, 0.1f, 2.15f, VIEW_THETA, 67.1f);

    // Launch abort tower: truss mast, fin attachments and a slender ogive nose.
    upper.get(DS).addCylinder(0.55f, 0.55f, 0.35f, 48, T(0.0f, 70.5f, 0.0f), true);
    upper.get(DS).addCylinder(0.09f, 0.09f, 3.9f, 16, T(0.0f, 72.5f, 0.0f), false);
    const float trussBottom = 70.68f, trussTop = 74.35f;
    for (float sx : {-1.0f, 1.0f}) {
        for (float sz : {-1.0f, 1.0f}) {
            upper.get(RS).addBeam(
                {sx * 0.26f, trussBottom, sz * 0.26f},
                {sx * 0.18f, trussTop, sz * 0.18f},
                0.06f, 0.06f);
        }
    }
    for (float y = 71.15f; y < trussTop - 0.2f; y += 0.72f) {
        const float half = lerpf(0.255f, 0.19f, (y - trussBottom) / (trussTop - trussBottom));
        upper.get(RS).addBeam({-half, y, -half}, {half, y, -half}, 0.045f, 0.045f);
        upper.get(RS).addBeam({-half, y, half}, {half, y, half}, 0.045f, 0.045f);
        upper.get(RS).addBeam({-half, y, -half}, {-half, y, half}, 0.045f, 0.045f);
        upper.get(RS).addBeam({half, y, -half}, {half, y, half}, 0.045f, 0.045f);
    }
    for (int i = 0; i < 4; i++) {
        const float th = float(i) * PI / 2.0f + PI / 4.0f;
        placeOnCylinder(upper, RS, 0.48f, 0.74f, 0.055f, 0.56f, th, 72.1f);
    }
    upper.get(RS).addCylinder(0.245f, 0.245f, 0.18f, 32, T(0.0f, 74.42f, 0.0f), true);
    upper.get(W).add(latheGeometry(
        {{0.225f, 74.35f}, {0.238f, 74.62f}, {0.172f, 75.4f}, {0.078f, 76.25f}, {0.018f, 76.8f}}, 64));
    upper.get(OR).addCylinder(0.239f, 0.236f, 0.14f, 48, T(0.0f, 74.72f, 0.0f), false);

    // Upper-stage bottom closure and a vacuum engine, hidden inside the core's
    // interstage until the core is staged away.
    upper.get(DS).addCylinder(2.56f, 2.56f, 0.12f, 96, T(0.0f, 51.76f, 0.0f), true);
    upper.get(m.engineDark).addCylinder(0.62f, 0.72f, 1.25f, 32, T(0.0f, 51.08f, 0.0f), true);
    addNozzle(upper, 0.0f, 0.0f, 51.2f, 4.2f, 1.25f, 0.32f, NZ, NZ, 40);

    markDynamic(upper.finish(upperNode, {0.0f, -UPPER_REF_Y, 0.0f}, "rocket-upper-"));

    // -------------------------------------------------------------------------
    // Side boosters, each in its own local frame so they can tumble cleanly.
    // -------------------------------------------------------------------------
    std::vector<Node*> boosterNodes;
    std::vector<Node*> boosterFlames;
    for (float side : {-1.0f, 1.0f}) {
        PartMap bp;
        bp.get(CO).addCylinder(2.07f, 2.07f, 3.0f, 80, T(0.0f, 1.9f, 0.0f), false);
        bp.get(DS).addCylinder(2.03f, 2.03f, 0.22f, 72, T(0.0f, 0.48f, 0.0f), true);
        bp.get(W).addCylinder(2.06f, 2.06f, 37.2f, 80, T(0.0f, 22.0f, 0.0f), false);
        bp.get(CO).addCylinder(2.065f, 2.065f, 1.0f, 80, T(0.0f, 39.2f, 0.0f), false);
        bp.get(NV).addCylinder(2.065f, 2.065f, 0.8f, 80, T(0.0f, 40.1f, 0.0f), false);
        bp.get(W).add(latheGeometry(ogiveProfile(2.06f, 40.5f, 49.2f, 0.08f, 18), 80));
        bp.get(CO).add(latheGeometry({{0.16f, 49.05f}, {0.11f, 49.32f}, {0.035f, 49.5f}}, 40));
        for (float y : {8.0f, 15.0f, 22.0f, 29.0f, 35.2f}) {
            bp.get(CR).addCylinder(2.067f, 2.067f, 0.07f, 80, T(0.0f, y, 0.0f), false);
        }
        bp.get(CO).addCylinder(2.067f, 2.067f, 1.1f, 80, T(0.0f, 35.55f, 0.0f), false);
        bp.get(NV).addCylinder(2.068f, 2.068f, 0.25f, 80, T(0.0f, 36.22f, 0.0f), false);
        bp.get(DS).addCylinder(2.075f, 2.075f, 0.12f, 80, T(0.0f, 3.36f, 0.0f), false);
        bp.get(DS).addCylinder(2.075f, 2.075f, 0.12f, 80, T(0.0f, 38.64f, 0.0f), false);
        addRaceway(bp, m.towerSteel, RS, 2.06f, 0.96f, 4.1f, 38.4f, 1.55f, 0.08f);
        placeOnCylinder(bp, DS, 1.1f, 1.5f, 0.26f, 2.15f, 0.96f, 37.4f);
        // Two engines per booster.
        addNozzle(bp, -0.85f, 0.0f, 0.95f, 4.25f, 0.56f, 0.215f, NZ, NZ, 36);
        addNozzle(bp, 0.85f, 0.0f, 0.95f, 4.25f, 0.56f, 0.215f, NZ, NZ, 36);
        bp.get(m.engineDark).addCylinder(0.26f, 0.3f, 0.5f, 18, T(-0.85f, 0.86f, 0.0f), true);
        bp.get(m.engineDark).addCylinder(0.26f, 0.3f, 0.5f, 18, T(0.85f, 0.86f, 0.0f), true);
        // Structural attach fittings against the core (local x, toward the core).
        for (float y : {7.5f, 22.5f, 35.0f}) {
            bp.get(DS).addBox(0.6f, 0.42f, 1.1f, T(-side * 2.10f, y, 0.0f));
        }
        // Aft hold-down lugs.
        for (float z : {-0.95f, 0.95f}) {
            bp.get(DS).addBox(0.38f, 0.6f, 0.45f, T(0.0f, 1.3f, z));
        }

        const std::string suffix = side > 0 ? "r" : "l";
        Node* node = new Node("rocket-booster-" + suffix);
        node->position = {side * 4.82f, BOOSTER_REF_Y, 0.0f};
        root->add(node);
        markDynamic(bp.finish(node, {0.0f, -BOOSTER_REF_Y, 0.0f}, "rocket-booster-" + suffix + "-"));
        boosterNodes.push_back(node);
    }

    // ----- Decals --------------------------------------------------------
    const std::string ink = "#0f1827";
    const std::string inkLight = "#f4efe4";
    const std::string inkWarm = "#d95821";

    WordmarkOpts wordmarkOpts;
    wordmarkOpts.mark = ink;
    wordmarkOpts.accent = inkWarm;
    wordmarkOpts.text = "LONG ASCENT";
    Material* fairingWordmark = decalMaterial(wordmarkTexture(wordmarkOpts), "decal-fairing-wordmark");
    addDecal(upperNode, "decal-fairing-wordmark", curvedDecalGeometry(
        2.55f, VIEW_THETA, 1.95f, 62.1f, 63.97f, 64), fairingWordmark, {0.0f, -UPPER_REF_Y, 0.0f})->dynamic = true;

    FitOpts subOpts;
    subOpts.width = 1024; subOpts.height = 128; subOpts.fill = ink; subOpts.fitW = 0.9f; subOpts.fitH = 0.76f; subOpts.tracking = 8.0f;
    Material* smallInk = decalMaterial(fittedText("MERIDIAN LAUNCH SYSTEMS", subOpts), "decal-fairing-sub");
    addDecal(upperNode, "decal-fairing-sub", curvedDecalGeometry(
        2.55f, VIEW_THETA, 1.55f, 61.34f, 61.84f, 56), smallInk, {0.0f, -UPPER_REF_Y, 0.0f})->dynamic = true;

    FitOpts coreNumOpts;
    coreNumOpts.width = 512; coreNumOpts.height = 384; coreNumOpts.fill = inkLight;
    coreNumOpts.fitW = 0.78f; coreNumOpts.fitH = 0.8f; coreNumOpts.tracking = 4.0f;
    Material* coreNumeral = decalMaterial(fittedText("07", coreNumOpts), "decal-core-07");
    addDecal(coreNode, "decal-core-07", curvedDecalGeometry(
        2.602f, VIEW_THETA + 0.02f, 1.18f, 19.8f, 22.5f, 48), coreNumeral, {0.0f, -CORE_REF_Y, 0.0f})->dynamic = true;

    FitOpts coreTitleOpts;
    coreTitleOpts.width = 1024; coreTitleOpts.height = 160; coreTitleOpts.fill = inkLight;
    coreTitleOpts.fitW = 0.9f; coreTitleOpts.fitH = 0.74f; coreTitleOpts.tracking = 10.0f;
    Material* coreTitle = decalMaterial(fittedText("LONG ASCENT", coreTitleOpts), "decal-core-title");
    addDecal(coreNode, "decal-core-title", curvedDecalGeometry(
        2.602f, VIEW_THETA, 1.5f, 41.85f, 42.37f, 48), coreTitle, {0.0f, -CORE_REF_Y, 0.0f})->dynamic = true;

    FitOpts boosterOpts;
    boosterOpts.width = 1024; boosterOpts.height = 224; boosterOpts.fill = ink;
    boosterOpts.fitW = 0.88f; boosterOpts.fitH = 0.76f; boosterOpts.tracking = 4.0f;
    Material* boosterWord = decalMaterial(fittedText("MERIDIAN", boosterOpts), "decal-booster-word");
    for (int i = 0; i < 2; i++) {
        addDecal(boosterNodes[size_t(i)], std::string("decal-booster-") + (i == 0 ? "l" : "r"), curvedDecalGeometry(
            2.062f, VIEW_THETA, 1.78f, 30.55f, 32.68f, 44), boosterWord, {0.0f, -BOOSTER_REF_Y, 0.0f})->dynamic = true;
    }

    // ----- Exhaust groups -------------------------------------------------
    Node* coreFlame = makeFlame("core-flame", 2.15f, 15.0f, 1.35f, 7.5f);
    coreFlame->position = {0.0f, CORE_EXIT_Y - CORE_REF_Y, 0.0f};
    coreNode->add(coreFlame);

    Node* upperFlame = makeFlame("upper-flame", 2.3f, 25.0f, 1.0f, 10.0f);
    upperFlame->position = {0.0f, UPPER_EXIT_Y - UPPER_REF_Y, 0.0f};
    upperNode->add(upperFlame);

    for (int i = 0; i < 2; i++) {
        Node* flame = makeFlame(std::string("booster-flame-") + (i == 0 ? "l" : "r"), 1.55f, 12.0f, 0.9f, 6.0f);
        flame->position = {0.0f, BOOSTER_EXIT_Y - BOOSTER_REF_Y, 0.0f};
        boosterNodes[size_t(i)]->add(flame);
        boosterFlames.push_back(flame);
    }

    RocketHandles r;
    r.base = {0.0f, ROCKET_BASE, 0.0f};
    r.topY = ROCKET_BASE + 76.8f;
    r.topLocalY = 76.8f;
    r.root = root;
    r.core.node = coreNode;
    r.core.refY = CORE_REF_Y;
    r.core.exit = {0.0f, CORE_EXIT_Y, 0.0f};
    r.core.exitY = CORE_EXIT_Y;
    r.core.flame = coreFlame;
    r.upper.node = upperNode;
    r.upper.refY = UPPER_REF_Y;
    r.upper.exit = {0.0f, UPPER_EXIT_Y, 0.0f};
    r.upper.exitY = UPPER_EXIT_Y;
    r.upper.flame = upperFlame;
    r.boosters.nodes = boosterNodes;
    r.boosters.flames = boosterFlames;
    r.boosters.refY = BOOSTER_REF_Y;
    r.boosters.exitY = BOOSTER_EXIT_Y;
    r.boosters.exits = {{-4.82f, BOOSTER_EXIT_Y, 0.0f}, {4.82f, BOOSTER_EXIT_Y, 0.0f}};
    return r;
}

} // namespace

Rocket::Rocket(MeridianMaterials& m) : Object("rocket") {
    position = {0.0f, ROCKET_BASE, 0.0f};
    handles_ = buildRocket(this, m);
}

} // namespace game
