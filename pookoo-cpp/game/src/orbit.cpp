// Long Ascent — Rocket Pod in Orbit scene (C++ implementation).
//
// A free-flying crewed rocket pod (RP-01) keeps station 120 km above the
// 600 km Nerid globe: a ceramic command capsule with crew windows and a
// docking collar sits on a gold-foil service module, two solar wings and a
// single vacuum engine. The planet turns beneath it while the pod makes a
// slow roll, and a navigation strobe pulses on the capsule shoulder.
//
// World units are metres, Y is up. The planet centre sits at y = -PLANET_RADIUS
// so the pod lives at y = ORBIT_ALTITUDE and the scaled-space planet shader
// reads the camera's altitude directly, exactly as it does at the end of a
// Long Ascent flight.
#include "longascent/orbit.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "pookoo/canvas2d.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"

namespace longascent {
namespace {

using namespace pookoo;

// The pod starts turned just far enough to show its windows, "RP-01" label and
// both solar wings; the planet begins over the open ocean of the launch
// meridian's morning hemisphere instead of the polar cloud sheet.
constexpr float POD_YAW_START = 0.03f;
constexpr float POD_YAW_RATE = 0.009f;
constexpr float PLANET_YAW_START = 5.72f;
constexpr float PLANET_SPIN_RATE = 0.0045f;

// ---------------------------------------------------------------------------
// Merging builder keyed by material (the orbit scene's pods are small enough
// that each material still collapses to one draw call).
// ---------------------------------------------------------------------------

struct PartMap {
    std::vector<std::pair<Material*, MeshBuilder*>> map;

    MeshBuilder& get(Material* mat) {
        for (auto& kv : map) {
            if (kv.first == mat) return *kv.second;
        }
        MeshBuilder* b = new MeshBuilder(mat ? mat->name : std::string("material"));
        map.emplace_back(mat, b);
        return *b;
    }

    std::vector<Mesh*> finish(Node* container, const std::string& prefix, bool dynamic) {
        std::vector<Mesh*> meshes;
        for (auto& kv : map) {
            Material* mat = kv.first;
            MeshBuilder* builder = kv.second;
            Mesh* mesh = new Mesh(new Geometry(builder->build()), mat, prefix + mat->name,
                                  mat->castShadow, true, dynamic);
            container->add(mesh);
            meshes.push_back(mesh);
            delete builder;
        }
        map.clear();
        return meshes;
    }
};

Material* inkMaterial(TextureAsset* tex, const std::string& name) {
    return material(name)
        .color("#ffffff").roughness(0.46f).metallic(0.0f).clearcoat(0.18f).clearcoatRoughness(0.2f)
        .transparent(true).side("double").shadows(false, true)
        .baseColor(tex).opacity(1.0f).lodBias(1.6f).build();
}

TextureAsset* wordmark(const std::string& text, float tracking, int height) {
    TextDecalOptions o;
    o.width = 1024;
    o.height = height;
    o.font = "800 230px \"Helvetica Neue\", Helvetica, Arial, sans-serif";
    o.fill = "#18202a";
    o.tracking = tracking;
    o.padding = 28.0f;
    return textDecal(text, o);
}

// A clean blue photovoltaic grid for the two solar wings.
TextureAsset* solarTexture() {
    return canvasTexture(512, 256, [](Canvas2D& ctx) {
        ctx.setFillStyle("#050b16");
        ctx.fillRect(0, 0, 512, 256);
        const int cols = 8, rows = 4;
        const float cw = 512.0f / float(cols), ch = 256.0f / float(rows);
        for (int r = 0; r < rows; r++) {
            for (int c = 0; c < cols; c++) {
                const float x = float(c) * cw + 3.0f;
                const float y = float(r) * ch + 3.0f;
                const float w = cw - 6.0f, h = ch - 6.0f;
                const float f = (float(r) * 0.17f + float(c) * 0.11f);
                const int rr = int(12 + 14 * f), gg = int(38 + 24 * f), bb = int(84 + 42 * f);
                CanvasGradient g = ctx.createLinearGradient(x, y, x + w, y + h);
                g.addColorStop(0.0f, "rgb(" + std::to_string(rr + 12) + "," + std::to_string(gg + 10) + "," + std::to_string(bb + 14) + ")");
                g.addColorStop(0.55f, "rgb(" + std::to_string(rr) + "," + std::to_string(gg) + "," + std::to_string(bb) + ")");
                g.addColorStop(1.0f, "rgb(" + std::to_string(std::max(2, rr - 8)) + "," + std::to_string(std::max(8, gg - 10)) + "," + std::to_string(std::max(20, bb - 22)) + ")");
                ctx.setFillStyle(g);
                ctx.fillRect(x, y, w, h);
                // Two hair-thin busbars per cell.
                ctx.setFillStyle("rgba(178, 200, 226, 0.30)");
                ctx.fillRect(x + w * 0.31f, y + 2.0f, 1.4f, h - 4.0f);
                ctx.fillRect(x + w * 0.64f, y + 2.0f, 1.4f, h - 4.0f);
                ctx.setFillStyle("rgba(7, 14, 28, 0.55)");
                ctx.fillRect(x, y + h * 0.5f - 0.8f, w, 1.6f);
            }
        }
    }, true, true, "orbit-solar-panel");
}

TextureAsset* emblemTexture() {
    return canvasTexture(256, 256, [](Canvas2D& ctx) {
        ctx.clearRect(0, 0, 256, 256);
        ctx.setLineWidth(11.0f);
        ctx.setStrokeStyle("#ff9a4d");
        ctx.beginPath();
        ctx.arc(128.0f, 128.0f, 96.0f, 0.0f, TAU);
        ctx.stroke();
        ctx.setLineWidth(4.0f);
        ctx.setStrokeStyle("rgba(24, 32, 42, 0.85)");
        ctx.beginPath();
        ctx.arc(128.0f, 128.0f, 82.0f, 0.0f, TAU);
        ctx.stroke();
        // A stylised pod and orbit swoosh.
        ctx.setFillStyle("#18202a");
        ctx.beginPath();
        ctx.ellipse(128.0f, 128.0f, 76.0f, 28.0f, -0.55f, 0.0f, TAU);
        ctx.stroke();
        ctx.beginPath();
        ctx.moveTo(128.0f, 66.0f);
        ctx.lineTo(148.0f, 112.0f);
        ctx.lineTo(148.0f, 162.0f);
        ctx.lineTo(108.0f, 162.0f);
        ctx.lineTo(108.0f, 112.0f);
        ctx.closePath();
        ctx.fill();
        ctx.setFillStyle("#ff9a4d");
        ctx.beginPath();
        ctx.moveTo(128.0f, 42.0f);
        ctx.lineTo(146.0f, 80.0f);
        ctx.lineTo(110.0f, 80.0f);
        ctx.closePath();
        ctx.fill();
    }, true, true, "orbit-rp01-emblem");
}

// The shared Nerid mask carries a dense cloud deck that works for the
// launch-coast hand-off but blankets the globe from low orbit, where the
// scaled-space cloud proxy turns into large flat white slabs. The orbit
// material keeps the ocean channel and clears the cloud channel: a clear
// orbital morning shows the actual coastlines, islands and ocean colour.
TextureAsset* clearOrbitClouds(const TextureAsset* src) {
    if (!src || src->width <= 0 || src->height <= 0 || src->pixels.empty()) return nullptr;
    std::vector<uint8_t> pixels = src->pixels;
    const int W = src->width, H = src->height;
    for (int j = 0; j < H; j++) {
        for (int i = 0; i < W; i++) {
            const size_t o = (size_t(j) * size_t(W) + size_t(i)) * 4;
            pixels[o + 1] = 0;
        }
    }
    return makeTextureAsset(src->width, src->height, std::move(pixels), false, src->mipmaps,
                            "orbit-nerid-mask");
}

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

// ---------------------------------------------------------------------------
// The pod itself
// ---------------------------------------------------------------------------

struct PodMaterials {
    Material* ceramic = nullptr;
    Material* module = nullptr;
    Material* metal = nullptr;
    Material* dark = nullptr;
    Material* glass = nullptr;
    Material* gold = nullptr;
    Material* solar = nullptr;
    Material* orange = nullptr;
    Material* nozzle = nullptr;
    Material* nozzleInner = nullptr;
    Material* beacon = nullptr;
};

PodMaterials buildPodMaterials() {
    PodMaterials m;
    m.ceramic = material("orbit-ceramic")
        .color("#e9e4d8").roughness(0.38f).metallic(0.04f).clearcoat(0.42f).clearcoatRoughness(0.18f)
        .detail(0.22f, 2.1f).build();
    m.module = material("orbit-service-white")
        .color("#c9cdd0").roughness(0.46f).metallic(0.16f).clearcoat(0.26f).clearcoatRoughness(0.24f)
        .detail(0.30f, 1.7f).build();
    m.metal = material("orbit-machined-metal")
        .color("#8b929c").roughness(0.33f).metallic(0.90f).clearcoat(0.15f)
        .detail(0.14f, 4.0f).build();
    m.dark = material("orbit-graphite")
        .color("#1c2128").roughness(0.41f).metallic(0.72f).detail(0.12f, 6.0f).build();
    m.glass = material("orbit-window-glass")
        .color("#08131f").roughness(0.055f).metallic(0.42f).clearcoat(0.92f).clearcoatRoughness(0.035f).build();
    m.gold = material("orbit-gold-foil")
        .color("#cc932f").roughness(0.29f).metallic(1.0f).clearcoat(0.12f).detail(0.36f, 7.0f).build();
    m.solar = material("orbit-solar-panel")
        .color("#ffffff").roughness(0.23f).metallic(0.42f).clearcoat(0.62f).clearcoatRoughness(0.04f)
        .baseColor(solarTexture()).build();
    m.orange = material("orbit-signal-orange")
        .color("#d85a21").roughness(0.44f).metallic(0.08f).clearcoat(0.30f).detail(0.18f, 2.6f).build();
    m.nozzle = material("orbit-niobium-nozzle")
        .color("#605850").roughness(0.27f).metallic(1.0f).clearcoat(0.1f)
        .detail(0.18f, 5.0f).build();
    m.nozzleInner = material("orbit-nozzle-interior")
        .color("#24201d").roughness(0.42f).metallic(0.85f).build();
    m.beacon = material("orbit-strobe")
        .color("#2a0905").roughness(0.3f).metallic(0.0f)
        .emissive("#ff4a20").emissiveIntensity(3.0f).shadows(false, false).build();
    return m;
}

// Builds the pod under `podRoot` in local coordinates (Y up, origin near the
// service module / capsule joint). Every mesh is marked dynamic because the
// root rolls slowly and its object uniforms must follow each frame.
void buildPod(Node* podRoot, const PodMaterials& m) {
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
    for (float th : {1.38f, 2.36f, 3.67f, 4.98f}) {
        std::vector<Vec3> pts;
        for (int i = 0; i <= 10; i++) {
            const float t = float(i) / 10.0f;
            const float y = lerpf(-1.37f, 0.34f, t);
            const float r = SM_R + 0.055f + std::sin(t * PI) * 0.015f;
            pts.push_back({std::cos(th) * r, y, std::sin(th) * r});
        }
        parts.get(m.metal).add(tubeGeometry(pts, 0.032f, 8));
    }

    // Gold-foil thermal blanket on two lower flanks.
    parts.get(m.gold).add(curvedDecalGeometry(SM_R, 1.66f, 0.80f, -1.37f, -0.73f, 26, 0.013f));
    parts.get(m.gold).add(curvedDecalGeometry(SM_R, -0.62f, 0.68f, -1.37f, -0.79f, 22, 0.013f));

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
        placeOnCylinder(parts, m.dark, 0.43f, 0.38f, 0.058f, 1.163f, th, 1.555f);
        placeOnCylinder(parts, m.glass, 0.32f, 0.275f, 0.070f, 1.176f, th, 1.555f);
        placeOnCylinder(parts, m.dark, 0.26f, 0.22f, 0.046f, 1.100f, th, 2.120f);
        placeOnCylinder(parts, m.glass, 0.180f, 0.145f, 0.058f, 1.110f, th, 2.120f);
    }

    // Recessed hatch handle and a small EVA handrail under the front window.
    placeOnCylinder(parts, m.metal, 0.46f, 0.045f, 0.06f, 1.37f, 0.92f, 0.985f);
    parts.get(m.metal).addBeam({0.84f, 0.99f, 0.98f}, {1.12f, 0.99f, 0.74f}, 0.035f, 0.035f);

    // Docking collar, petals and the central docking target.
    parts.get(m.metal).addCylinder(0.665f, 0.665f, 0.16f, 64, T(0.0f, 2.855f, 0.0f), true);
    parts.get(m.dark).addCylinder(0.520f, 0.520f, 0.085f, 48, T(0.0f, 2.965f, 0.0f), true);
    parts.get(m.orange).addCylinder(0.398f, 0.398f, 0.020f, 48, T(0.0f, 3.013f, 0.0f), false);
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
    std::vector<Mesh*> podMeshes = parts.finish(podRoot, "orbit-pod-", true);
    (void)podMeshes;

    // "RP-01" and the mission emblem are thin curved decals just above the
    // service module skin. They live in the transparent pass.
    TextureAsset* rp01 = wordmark("RP-01", 14.0f, 288);
    Mesh* label = new Mesh(
        new Geometry(curvedDecalGeometry(SM_R, 0.93f, 0.84f, -0.52f, -0.16f, 40, 0.014f)),
        inkMaterial(rp01, "orbit-decal-rp01"), "orbit-pod-decal-rp01", false, true, true);
    podRoot->add(label);

    TextureAsset* emblem = emblemTexture();
    Mesh* badge = new Mesh(
        new Geometry(curvedDecalGeometry(SM_R, 2.42f, 0.44f, -0.34f, 0.22f, 26, 0.014f)),
        inkMaterial(emblem, "orbit-decal-emblem"), "orbit-pod-decal-emblem", false, true, true);
    // Tint the emblem ink to white so only its orange ring and dark strokes read.
    podRoot->add(badge);

    // Always-on red strobe on the mast. The scene update pulses its emissive.
    Mesh* strobe = new Mesh(new Geometry(sphereGeometry(0.072f, 20, 12)), m.beacon,
                            "orbit-pod-strobe", false, false, true);
    strobe->position = {0.645f, 3.205f, 0.10f};
    podRoot->add(strobe);
}

} // namespace

const std::vector<CameraPreset>& orbitCameraPresets() {
    static const std::vector<CameraPreset> presets = {
        {"orbit", "Orbit", "NERID · LOW ORBIT", "Rocket Pod in Orbit", "120 KM · STABLE ORBIT",
         "A crewed rocket pod keeps station 120 kilometres above Nerid, its ceramic capsule, gold-foil service module and vacuum engine turned toward the sun.",
         {11.0f, ORBIT_ALTITUDE + 8.65f, 14.0f}, {0.0f, ORBIT_ALTITUDE + 0.15f, 0.0f}, 46.0f,
         {0.012f, 0.006f, 0.035f}},
        {"limb", "Limb", "ORBITAL MORNING · THE LIMB", "The Blue Limb", "HORIZON · 1,050 KM",
         "Airglow traces the planet's edge while open ocean and island chains slide beneath the pod's solar wings.",
         {9.0f, ORBIT_ALTITUDE + 8.65f, 9.5f}, {0.0f, ORBIT_ALTITUDE + 0.15f, 0.0f}, 44.0f,
         {0.010f, 0.006f, 0.030f}},
        {"pod", "Pod", "RP-01 · CREW VEHICLE", "Rocket Pod RP-01", "CREW OF THREE · NOMINAL",
         "Docking collar, four crew windows, RCS quads and a gold-foil service module, wrapped around a single vacuum engine.",
         {5.2f, ORBIT_ALTITUDE + 4.35f, 6.8f}, {0.0f, ORBIT_ALTITUDE + 0.0f, 0.0f}, 46.0f,
         {0.009f, 0.006f, 0.030f}},
        {"planet", "Planet", "NERID · NADIR VIEW", "Nerid from 120 km", "DAYSIDE · TERMINATOR",
         "The globe turns under the pod: open ocean, island chains and the shadow line across the dayside.",
         {18.0f, ORBIT_ALTITUDE + 25.0f, 21.0f}, {0.0f, ORBIT_ALTITUDE + 0.15f, 0.0f}, 47.0f,
         {0.008f, 0.005f, 0.035f}},
        {"terminator", "Terminator", "SHADOW SIDE · ORBITAL DAWN", "Terminator Pass", "LOW SUN · ORBIT NIGHT",
         "The pod crosses from night into day, a thin blue rim separating the planet from the stars.",
         {-9.0f, ORBIT_ALTITUDE + 12.0f, 10.0f}, {0.0f, ORBIT_ALTITUDE + 0.10f, 0.0f}, 44.0f,
         {0.011f, 0.006f, 0.030f}},
    };
    return presets;
}

OrbitWorld* buildOrbitScene() {
    Scene* scene = new Scene("Rocket Pod in Orbit");

    // The sun sits off to the right-front of the default framing: the pod's
    // sunward flank is bright, the planet carries a terminator across its
    // nightside, and the empty sky is black enough for the stars to read.
    scene->sky.azimuth = 1.95f;
    scene->sky.elevation = 26.0f;
    scene->sky.sunColor = {1.0f, 0.95f, 0.88f};
    scene->sky.directIntensity = 8.0f;
    scene->sky.skyIntensity = 0.048f;
    scene->sky.mieScale = 0.55f;
    scene->sky.rayleighScale = 1.25f;
    scene->sky.mieG = 0.78f;
    scene->sky.sunAngularRadius = 0.0072f;
    scene->sky.sunDiskIntensity = 180.0f;
    scene->sky.sunDiskScale = 1.0f;
    // No atmosphere deck: the volumetric cloud pass retires and the planet's
    // own painted cloud field carries the weather.
    scene->sky.cloudCoverage = 0.0f;
    scene->sky.cloudDensity = 0.0f;
    scene->sky.cloudThickness = 0.0f;
    scene->sky.cloudSpeed = 0.0f;
    scene->sky.cirrus = 0.0f;
    scene->sky.cloudOffset = {0.0f, 0.0f};
    scene->sky.horizonHaze = 0.0f;
    scene->sky.starIntensity = 1.65f;

    scene->fog.density = 0.0f;
    scene->fog.heightFalloff = 0.0005f;
    scene->fog.maxOpacity = 0.0f;
    scene->fog.sunScatter = 0.0f;
    scene->fog.color = {0.02f, 0.03f, 0.05f};

    scene->post.exposure = 0.88f;
    scene->post.bloomIntensity = 0.62f;
    scene->post.bloomThreshold = 1.0f;
    scene->post.bloomKnee = 0.5f;
    scene->post.saturation = 1.10f;
    scene->post.contrast = 0.22f;
    scene->post.vignette = 0.28f;
    scene->post.grain = 0.012f;
    scene->post.chromaticAberration = 0.0006f;
    scene->post.flare = 0.7f;

    scene->time = 0.0f;
    scene->camera.near = 0.8f;
    scene->camera.far = PLANET_VIEW_FAR;

    // ---- The turning Nerid globe -----------------------------------------
    PlanetHandles planet = buildNeridPlanet(scene, true);
    Node* planetRoot = planet.root;
    if (planetRoot) {
        planetRoot->rotation = {0.0f, PLANET_YAW_START, 0.0f};
        if (Mesh* surface = dynamic_cast<Mesh*>(planet.surface)) surface->dynamic = true;
        if (Mesh* atmosphere = dynamic_cast<Mesh*>(planet.atmosphere)) {
            // The shared 70 km shell is sized for the high-altitude flight
            // hand-off. Seen from low orbit it reads as a second blue disc
            // hovering above the globe, with the solid limb cutting a hard
            // arc across it. The planet shader's own limb haze is the cleaner
            // airglow here, so the shell stays off in this scene.
            atmosphere->visible = false;
        }
        if (Mesh* surface = dynamic_cast<Mesh*>(planet.surface)) {
            if (surface->material) {
                surface->material->color = {0.68f, 0.72f, 0.78f};
                TextureAsset* thinMask = clearOrbitClouds(surface->material->textures[TextureEmissive]);
                if (thinMask) surface->material->textures[TextureEmissive] = thinMask;
            }
        }
    }

    // ---- The rocket pod ---------------------------------------------------
    PodMaterials pm = buildPodMaterials();
    Node* podRoot = new Node("orbit-pod");
    podRoot->position = {0.0f, ORBIT_ALTITUDE, 0.0f};
    podRoot->rotation = {0.045f, POD_YAW_START, -0.02f};
    scene->add(podRoot);
    buildPod(podRoot, pm);

    // A cool planet-shine fill under the pod keeps the shaded service module
    // and nozzle readable without flattening the single-sun key light.
    scene->addPointLight(PointLight{"orbit-planetshine", {1.5f, ORBIT_ALTITUDE - 8.0f, 4.0f},
                                    colorHex("#6f8fd4"), 34.0f, 26.0f});
    scene->addPointLight(PointLight{"orbit-rim", {-5.0f, ORBIT_ALTITUDE + 2.5f, -3.0f},
                                    colorHex("#ffb377"), 9.0f, 20.0f});

    // The pod's self-shadow bounds are explicit so the sun map stays centred
    // 120 km above the local zero plane.
    scene->shadowBounds.min = {-6.2f, ORBIT_ALTITUDE - 4.1f, -3.6f};
    scene->shadowBounds.max = {6.2f, ORBIT_ALTITUDE + 4.1f, 3.6f};
    scene->hasShadowBounds = true;

    const CameraPreset& hero = orbitCameraPresets()[0];
    scene->camera.setPose(hero.position, hero.target, hero.fovY);

    OrbitWorld* world = new OrbitWorld();
    world->scene = scene;
    world->planet = planet;
    world->planetRoot = planetRoot;
    world->podRoot = podRoot;
    world->beaconMaterial = pm.beacon;

    Material* beacon = pm.beacon;
    scene->onUpdate = [planetRoot, podRoot, beacon](float, float t) {
        if (planetRoot) planetRoot->rotation.y = PLANET_YAW_START + t * PLANET_SPIN_RATE;
        if (podRoot) {
            podRoot->rotation.y = POD_YAW_START + t * POD_YAW_RATE;
            // A very small breathing roll makes the orbit feel free-flying.
            podRoot->rotation.z = -0.02f + std::sin(t * 0.23f) * 0.005f;
        }
        if (beacon) {
            const float pulse = 0.5f + 0.5f * std::sin(t * 4.3f - 0.8f);
            float flash = pulse * pulse; flash *= flash; flash *= flash; // ^8
            beacon->emissiveIntensity = 1.3f + 19.0f * flash;
        }
    };

    scene->userData["planet"] = &world->planet;
    scene->userData["orbit"] = world;
    return world;
}

} // namespace longascent
