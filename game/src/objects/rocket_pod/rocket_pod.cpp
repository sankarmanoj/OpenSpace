// Long Ascent — the free-flying RP-01 rocket pod of the low-orbit scene.
#include "game/objects/rocket_pod/rocket_pod.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "game/common/part_map.hpp"
#include "../../scenes/orbit/materials/pod_materials.hpp"
#include "../../scenes/orbit/textures/pod_textures.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"

namespace game {
namespace {

using namespace pookoo;

// ---------------------------------------------------------------------------
// Little placement helpers
// ---------------------------------------------------------------------------

void placeOnCylinder(PartMap& pm, Material* mat, float w, float h, float d,
                     float radius, float theta, float y) {
    const float c = std::cos(theta), s = std::sin(theta);
    const Mat4 mtx = m4Mul(m4Translation(c * radius, y, s * radius),
                           m4RotationY(PI / 2.0f - theta));
    pm.get(mat).add(boxGeometry(w, h, d), mtx);
}

void addBell(PartMap& pm, Material* outerMat, Material* innerMat, float topY, float length,
             float exitR, float throatR, int segments) {
    const float yExit = topY - length;
    std::vector<Vec2> outer, inner;
    for (int i = 0; i <= 14; i++) {
        const float s = float(i) / 14.0f;
        outer.push_back({throatR + (exitR - throatR) * std::pow(1.0f - s, 1.34f),
                         yExit + s * length});
    }
    for (int i = int(outer.size()) - 1; i >= 0; i--) {
        const float r = outer[size_t(i)].x, y = outer[size_t(i)].y;
        inner.push_back({r * 0.925f, y - (y - yExit) * 0.03f + 0.055f});
    }
    pm.get(outerMat).add(latheGeometry(outer, segments));
    pm.get(innerMat).add(latheGeometry(inner, segments));
}

// Builds the pod under `podRoot` in local coordinates (Y up, origin near the
// service module / capsule joint). Every mesh is marked dynamic because the
// root rolls slowly and its object uniforms must follow each frame.
void buildPod(Node* podRoot, const orbit::PodMaterials& m) {
    PartMap parts;
    const auto T = [](float x, float y, float z) { return m4Translation(x, y, z); };

    // ---- Service module ---------------------------------------------------
    const float SM_R = 1.50f;
    parts.get(m.module).addCylinder(SM_R, SM_R, 2.05f, 96, T(0.0f, -0.475f, 0.0f), false);
    parts.get(m.dark).addCylinder(1.53f, 1.53f, 0.17f, 96, T(0.0f, -1.50f, 0.0f), true);
    parts.get(m.orange).addCylinder(1.512f, 1.512f, 0.125f, 96, T(0.0f, 0.415f, 0.0f), false);
    parts.get(m.dark).addCylinder(1.515f, 1.515f, 0.065f, 96, T(0.0f, 0.512f, 0.0f), false);
    parts.get(m.metal).addCylinder(1.515f, 1.515f, 0.055f, 96, T(0.0f, -0.67f, 0.0f), false);

    // Structural ribs and external raceways.
    for (float th : {0.30f, 1.61f, 2.92f, 4.23f, 5.54f}) {
        placeOnCylinder(parts, m.metal, 0.105f, 1.86f, 0.065f, SM_R + 0.005f, th, -0.48f);
    }
    for (float th : {1.78f, 2.52f, 3.70f, 4.98f}) {
        std::vector<Vec3> pts;
        for (int i = 0; i <= 10; i++) {
            const float t = float(i) / 10.0f;
            const float y = lerpf(-1.37f, 0.34f, t);
            const float r = SM_R + 0.055f + std::sin(t * PI) * 0.015f;
            pts.push_back({std::cos(th) * r, y, std::sin(th) * r});
        }
        parts.get(m.metal).add(tubeGeometry(pts, 0.032f, 8));
    }

    // Gold-foil thermal blanket on the front-left flank and the shadowed side.
    parts.get(m.gold).add(curvedDecalGeometry(SM_R, 1.32f, 0.62f, -1.37f, -0.74f, 26, 0.013f));
    parts.get(m.gold).add(curvedDecalGeometry(SM_R, -0.62f, 0.68f, -1.37f, -0.79f, 22, 0.013f));

    // A ring of flush-fastener heads around the lower service-module seam.
    for (int i = 0; i < 40; i++) {
        const float th = float(i) * TAU / 40.0f + 0.04f;
        const float r = SM_R + 0.012f;
        parts.get(m.metal).addSphere(0.021f, 8, 6, T(std::cos(th) * r, -0.625f, std::sin(th) * r));
    }

    // Four spherical pressurant tanks around the base of the service module.
    for (int i = 0; i < 4; i++) {
        const float th = 0.34f + float(i) * PI / 2.0f;
        const float rr = 1.58f;
        const float px = std::cos(th) * rr, pz = std::sin(th) * rr;
        parts.get(m.metal).addSphere(0.27f, 24, 16, T(px, -1.15f, pz));
        parts.get(m.dark).addCylinder(0.095f, 0.095f, 0.22f, 16, T(px * 0.91f, -0.98f, pz * 0.91f), true);
    }

    // Reaction-control quads near the top of the service module.
    for (int i = 0; i < 4; i++) {
        const float th = 0.92f + float(i) * PI / 2.0f;
        placeOnCylinder(parts, m.dark, 0.34f, 0.24f, 0.19f, SM_R + 0.02f, th, 0.24f);
        // Two tiny thruster throats on each quad, angled up and down.
        for (float dy : {-0.11f, 0.11f}) {
            const float c = std::cos(th), s = std::sin(th);
            const Mat4 rot = m4Mul(m4Translation(c * (SM_R + 0.19f), 0.24f + dy, s * (SM_R + 0.19f)),
                                   m4RotationX(dy > 0.0f ? 0.55f : -0.55f));
            parts.get(m.dark).addCylinder(0.040f, 0.085f, 0.14f, 14, rot, true);
        }
    }

    // ---- Command capsule --------------------------------------------------
    const std::vector<Vec2> capsuleProfile = {
        {1.500f, 0.550f}, {1.520f, 0.680f}, {1.430f, 0.950f}, {1.280f, 1.330f},
        {1.080f, 1.750f}, {0.870f, 2.150f}, {0.710f, 2.480f}, {0.620f, 2.680f},
        {0.600f, 2.800f},
    };
    parts.get(m.ceramic).add(latheGeometry(capsuleProfile, 96));
    parts.get(m.dark).addCylinder(1.528f, 1.512f, 0.17f, 96, T(0.0f, 0.655f, 0.0f), false);
    parts.get(m.orange).addCylinder(1.472f, 1.462f, 0.085f, 96, T(0.0f, 0.855f, 0.0f), false);

    // Four large crew windows and four smaller overhead portholes.
    for (int i = 0; i < 4; i++) {
        const float th = 0.92f + float(i) * PI / 2.0f;
        // Dark gasket, bright metal frame, then the deep glossy glazing.
        placeOnCylinder(parts, m.dark, 0.44f, 0.39f, 0.045f, 1.160f, th, 1.555f);
        placeOnCylinder(parts, m.frame, 0.385f, 0.335f, 0.050f, 1.173f, th, 1.555f);
        placeOnCylinder(parts, m.glass, 0.300f, 0.250f, 0.060f, 1.188f, th, 1.555f);
        placeOnCylinder(parts, m.dark, 0.27f, 0.23f, 0.038f, 1.096f, th, 2.120f);
        placeOnCylinder(parts, m.frame, 0.220f, 0.180f, 0.045f, 1.106f, th, 2.120f);
        placeOnCylinder(parts, m.glass, 0.155f, 0.120f, 0.055f, 1.118f, th, 2.120f);
    }

    // Recessed hatch handle and a small EVA handrail under the front window.
    placeOnCylinder(parts, m.metal, 0.46f, 0.045f, 0.06f, 1.37f, 0.92f, 0.985f);
    parts.get(m.metal).addBeam({0.84f, 0.99f, 0.98f}, {1.12f, 0.99f, 0.74f}, 0.035f, 0.035f);

    // Docking collar, petals and the central docking target.
    parts.get(m.metal).addCylinder(0.665f, 0.665f, 0.16f, 64, T(0.0f, 2.855f, 0.0f), true);
    parts.get(m.dark).addCylinder(0.520f, 0.520f, 0.085f, 48, T(0.0f, 2.965f, 0.0f), true);
    parts.get(m.orange).addCylinder(0.398f, 0.398f, 0.020f, 48, T(0.0f, 3.013f, 0.0f), false);
    parts.get(m.dark).addBox(0.60f, 0.012f, 0.036f, T(0.0f, 3.026f, 0.0f));
    parts.get(m.dark).addBox(0.60f, 0.012f, 0.036f, m4Mul(m4RotationY(PI / 2.0f), T(0.0f, 3.026f, 0.0f)));
    parts.get(m.metal).addCylinder(0.070f, 0.070f, 0.095f, 24, T(0.0f, 3.055f, 0.0f), true);
    for (int i = 0; i < 4; i++) {
        const float th = PI / 4.0f + float(i) * PI / 2.0f;
        placeOnCylinder(parts, m.metal, 0.13f, 0.20f, 0.085f, 0.645f, th, 2.925f);
    }

    // Whip antennas and the navigation strobe mast.
    parts.get(m.metal).addStrut({-0.36f, 2.80f, 0.28f}, {-1.02f, 3.58f, 0.50f}, 0.018f, 7);
    parts.get(m.metal).addStrut({0.34f, 2.80f, -0.24f}, {0.94f, 3.46f, -0.36f}, 0.016f, 7);
    parts.get(m.metal).addStrut({0.58f, 2.78f, 0.10f}, {0.64f, 3.16f, 0.10f}, 0.022f, 8);

    // ---- Vacuum engine ----------------------------------------------------
    parts.get(m.metal).addCylinder(0.73f, 0.86f, 0.43f, 64, T(0.0f, -1.63f, 0.0f), true);
    parts.get(m.dark).addCylinder(0.90f, 0.90f, 0.09f, 64, T(0.0f, -1.845f, 0.0f), true);
    parts.get(m.metal).addCylinder(0.38f, 0.44f, 0.26f, 48, T(0.0f, -1.99f, 0.0f), true);
    addBell(parts, m.nozzle, m.nozzleInner, -2.10f, 1.38f, 0.97f, 0.34f, 64);
    for (float s : {0.27f, 0.60f}) {
        const float y = -2.10f - 1.38f + s * 1.38f;
        const float r = 0.34f + (0.97f - 0.34f) * std::pow(1.0f - s, 1.34f);
        parts.get(m.metal).addCylinder(r + 0.013f, r + 0.013f, 0.032f, 64, T(0.0f, y, 0.0f), false);
    }
    for (int i = 0; i < 4; i++) {
        const float th = PI / 4.0f + float(i) * PI / 2.0f;
        const float px = std::cos(th) * 0.74f, pz = std::sin(th) * 0.74f;
        parts.get(m.dark).addCylinder(0.085f, 0.16f, 0.25f, 16, T(px, -1.88f, pz), true);
    }

    // ---- Solar wings ------------------------------------------------------
    for (int side : {-1, 1}) {
        const float s = float(side);
        // Hinge bar and two deployment braces out to the panel.
        parts.get(m.metal).addCylinder(0.085f, 0.085f, 1.30f, 20, T(s * 1.92f, -0.35f, 0.0f), true);
        parts.get(m.metal).addBeam({s * 1.48f, -0.16f, 0.0f}, {s * 1.92f, -0.16f, 0.0f}, 0.13f, 0.13f);
        parts.get(m.metal).addBeam({s * 1.48f, -0.64f, 0.0f}, {s * 1.92f, -0.64f, 0.0f}, 0.13f, 0.13f);
        parts.get(m.dark).addBeam({s * 1.92f, 0.22f, 0.0f}, {s * 2.24f, 0.34f, 0.0f}, 0.06f, 0.06f);
        parts.get(m.dark).addBeam({s * 1.92f, -0.92f, 0.0f}, {s * 2.24f, -1.04f, 0.0f}, 0.06f, 0.06f);

        // Two-panel photovoltaic wing with a graphite frame.
        const float cx = s * 3.48f;
        parts.get(m.solar).addBox(3.02f, 1.28f, 0.055f, T(cx, -0.35f, 0.0f));
        parts.get(m.dark).addBox(3.10f, 0.070f, 0.090f, T(cx, -0.35f + 0.675f, 0.0f));
        parts.get(m.dark).addBox(3.10f, 0.070f, 0.090f, T(cx, -0.35f - 0.675f, 0.0f));
        parts.get(m.dark).addBox(0.070f, 1.42f, 0.090f, T(cx + 1.515f, -0.35f, 0.0f));
        parts.get(m.dark).addBox(0.070f, 1.42f, 0.090f, T(cx - 1.515f, -0.35f, 0.0f));
        parts.get(m.dark).addBox(0.050f, 1.29f, 0.080f, T(cx, -0.35f, 0.0f));
        // A slim radiator strip just inboard of the photovoltaic cells.
        parts.get(m.ceramic).addBox(0.15f, 1.27f, 0.070f, T(s * 2.17f, -0.35f, 0.0f));
    }

    // Merge all opaque pod parts under the root.
    std::vector<Mesh*> podMeshes = parts.finish(podRoot, {0.0f, 0.0f, 0.0f}, "orbit-pod-", true);
    (void)podMeshes;

    // "RP-01" is a painted opaque nameplate; the emblem uses an alpha-cutout
    // badge. Neither one goes through the transparent blend pass, so the
    // lettering stays locked to the hull while the camera moves.
    TextureAsset* rp01 = orbit::plaqueTexture();
    Mesh* label = new Mesh(
        new Geometry(curvedDecalGeometry(SM_R, 0.93f, 0.84f, -0.55f, -0.18f, 40, 0.020f)),
        orbit::podPlaqueMaterial(rp01, "orbit-decal-rp01"), "orbit-pod-decal-rp01", false, true, true);
    podRoot->add(label);

    TextureAsset* emblem = orbit::emblemTexture();
    Mesh* badge = new Mesh(
        new Geometry(curvedDecalGeometry(SM_R, 2.42f, 0.44f, -0.34f, 0.22f, 26, 0.020f)),
        orbit::podBadgeMaterial(emblem, "orbit-decal-emblem"), "orbit-pod-decal-emblem", false, true, true);
    podRoot->add(badge);

    // Matching nameplate and badge on the opposite flank. The orbit hero view
    // now looks at the pod from the sunward-limb side, so the far side should
    // carry the same RP-01 identity as the original front view.
    Mesh* labelBack = new Mesh(
        new Geometry(curvedDecalGeometry(SM_R, 0.93f + PI, 0.84f, -0.55f, -0.18f, 40, 0.020f)),
        label->material, "orbit-pod-decal-rp01-back", false, true, true);
    podRoot->add(labelBack);
    Mesh* badgeBack = new Mesh(
        new Geometry(curvedDecalGeometry(SM_R, 2.42f + PI, 0.44f, -0.34f, 0.22f, 26, 0.020f)),
        badge->material, "orbit-pod-decal-emblem-back", false, true, true);
    podRoot->add(badgeBack);

    // Always-on red strobe on the mast. The object update pulses its emissive.
    Mesh* strobe = new Mesh(new Geometry(sphereGeometry(0.072f, 20, 12)), m.beacon,
                            "orbit-pod-strobe", false, false, true);
    strobe->position = {0.645f, 3.205f, 0.10f};
    podRoot->add(strobe);
}

// Additive vacuum plume: a compact blue-white core inside a wide, faint
// expansion cone. The new plume shader softens the shell at its silhouette
// and fades it along the flow instead of pulsing; the node starts hidden and
// the controller scales it with throttle. Both meshes are dynamic so they
// follow the pod's attitude.
Node* buildEngineFlame(Node* podRoot) {
    Material* hot = material("orbit-engine-flame-hot")
        .shader("plume").color("#e8f4ff").emissive("#9ccfff").emissiveIntensity(8.0f)
        .transparent(true).opacity(0.55f).shadows(false, false).side("double")
        .params(0.80f, 1.90f, 0.20f, 0.35f).build();
    Material* outer = material("orbit-engine-flame-outer")
        .shader("plume").color("#7ab7ff").emissive("#3f7dff").emissiveIntensity(2.2f)
        .transparent(true).opacity(0.13f).shadows(false, false).side("double")
        .params(0.0f, 1.05f, 0.60f, 0.75f).build();

    Node* node = new Node("orbit-engine-flame");
    // Long, slightly over-expanded vacuum plume: the hot core tapers quickly,
    // while the outer shell opens to roughly 1.6 nozzle radii before fading.
    const std::vector<Vec2> outerProfile = {
        {1.02f, 0.0f}, {1.10f, -0.25f}, {1.25f, -0.80f}, {1.46f, -1.60f},
        {1.63f, -2.60f}, {1.60f, -3.80f}, {1.25f, -4.80f}, {0.55f, -5.50f},
        {0.06f, -5.85f},
    };
    const std::vector<Vec2> hotProfile = {
        {0.44f, 0.0f}, {0.50f, -0.25f}, {0.55f, -0.70f}, {0.50f, -1.40f},
        {0.36f, -2.10f}, {0.16f, -2.90f}, {0.03f, -3.40f},
    };
    Mesh* outerMesh = new Mesh(new Geometry(latheGeometry(outerProfile, 40)), outer,
                               "orbit-engine-flame-outer", false, false, true);
    Mesh* hotMesh = new Mesh(new Geometry(latheGeometry(hotProfile, 32)), hot,
                             "orbit-engine-flame-hot", false, false, true);
    node->add(outerMesh);
    node->add(hotMesh);
    node->position = {0.0f, -3.48f, 0.0f};
    node->visible = false;
    podRoot->add(node);
    return node;
}

} // namespace

RocketPod::RocketPod() : Object("orbit-pod") {
    const orbit::PodMaterials materials = orbit::buildPodMaterials();
    beaconMaterial_ = materials.beacon;
    buildPod(this, materials);
    engineFlame_ = buildEngineFlame(this);
}

void RocketPod::update(float dt, float time) {
    (void)dt;
    if (!beaconMaterial_) return;
    const float pulse = 0.5f + 0.5f * std::sin(time * 4.3f - 0.8f);
    float flash = pulse * pulse; flash *= flash; flash *= flash; // ^8
    beaconMaterial_->emissiveIntensity = 1.3f + 19.0f * flash;
}

} // namespace game
