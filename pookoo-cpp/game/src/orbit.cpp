// Long Ascent — Rocket Pod in Orbit scene (C++ implementation).
//
// A free-flying crewed rocket pod (RP-01) keeps station in low orbit above the
// 600 km Earth globe: a ceramic command capsule with crew windows and a
// docking collar sits on a gold-foil service module, two solar wings and a
// single vacuum engine. The planet turns beneath it while the pod makes a
// slow roll, and a navigation strobe pulses on the capsule shoulder.
//
// World units are metres, Y is up. The planet centre sits at y = -PLANET_RADIUS
// so the pod lives at y = ORBIT_ALTITUDE and the scaled-space planet shader
// reads the camera's altitude directly, exactly as it does at the end of a
// Long Ascent flight. The globe itself is textured from NASA Blue Marble day
// and night imagery with a separate satellite cloud layer.
#include "longascent/orbit.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include <emscripten.h>
#include <emscripten/val.h>

#include "pookoo/canvas2d.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"

namespace longascent {
namespace {

using namespace pookoo;

// The pod starts turned just far enough to show its windows, "RP-01" label and
// both solar wings.
constexpr float POD_YAW_START = 0.03f;
constexpr float POD_YAW_RATE = 0.009f;
// Earth starts over the Mediterranean and North Africa, where the satellite
// maps show coastlines, islands and broken weather rather than one cloud sheet.
constexpr float EARTH_TILT = 0.46f;
constexpr float EARTH_SPIN_START = 0.57f;
constexpr float EARTH_SPIN_RATE = 0.0045f;

// Orbit-control tuning. The 430 kg main-engine load gives RP-01 about
// 112 m/s of ideal delta-v, enough to raise the orbit without being able to
// leave the planet's gravity well; the engine burns for roughly 2.4 minutes.
constexpr float ORBIT_G0 = 9.80665f;
constexpr float ORBIT_MU = ORBIT_G0 * PLANET_RADIUS * PLANET_RADIUS;
constexpr float ORBIT_ENGINE_THRUST = 10000.0f;
constexpr float ORBIT_ENGINE_ISP = 340.0f;
constexpr float ORBIT_DRY_MASS = 12570.0f;
constexpr float ORBIT_PROPELLANT = 430.0f;
constexpr float ORBIT_RCS_ACCEL = 0.22f;
constexpr float ORBIT_THROTTLE_RATE = 0.72f;
constexpr float ORBIT_MIN_SAFE_ALTITUDE = 8000.0f;
constexpr float ORBIT_PITCH_ACCEL = 0.46f;
constexpr float ORBIT_YAW_ACCEL = 0.46f;
constexpr float ORBIT_ROLL_ACCEL = 0.95f;
constexpr float ORBIT_PITCH_RATE = 0.55f;
constexpr float ORBIT_YAW_RATE = 0.55f;
constexpr float ORBIT_ROLL_RATE = 0.90f;
constexpr float ORBIT_MANUAL_DAMPING = 0.95f;
constexpr float ORBIT_SAS_RESPONSE = 5.0f;
constexpr float ORBIT_SAS_MAX_RATE = 0.85f;
constexpr float ORBIT_SAS_GAIN = 2.1f;
constexpr float ORBIT_WARP_STEPS[] = {1.0f, 5.0f, 20.0f, 100.0f};
constexpr int ORBIT_WARP_COUNT = int(sizeof(ORBIT_WARP_STEPS) / sizeof(ORBIT_WARP_STEPS[0]));

const char* const ORBIT_SAS_LABELS[] = {
    "STABILITY", "PROGRADE", "RETROGRADE", "RADIAL OUT", "RADIAL IN",
};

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

// A painted, fully opaque nameplate. Its whole surface is opaque so it renders
// in the opaque pass with depth writes instead of the transparent pass, which
// keeps the lettering locked to the hull at every camera angle.
TextureAsset* plaqueTexture() {
    return canvasTexture(1024, 288, [](Canvas2D& ctx) {
        ctx.setFillStyle("#0a1017");
        ctx.fillRect(0, 0, 1024, 288);
        // Instrument-style frame: a cool outer rule, a thin inner rule and an
        // orange service stripe along the lower edge.
        ctx.setStrokeStyle("#4b586b");
        ctx.setLineWidth(9.0f);
        ctx.beginPath();
        ctx.rect(9.0f, 9.0f, 1006.0f, 270.0f);
        ctx.stroke();
        ctx.setStrokeStyle("rgba(210, 224, 242, 0.20)");
        ctx.setLineWidth(2.0f);
        ctx.beginPath();
        ctx.rect(26.0f, 26.0f, 972.0f, 236.0f);
        ctx.stroke();
        ctx.setFillStyle("#ff8a3c");
        ctx.fillRect(48.0f, 46.0f, 14.0f, 196.0f);
        ctx.fillRect(96.0f, 250.0f, 832.0f, 7.0f);

        ctx.setTextBaseline("middle");
        ctx.setTextAlign("left");
        ctx.setFillStyle("rgba(236, 241, 248, 0.66)");
        ctx.setFont("700 34px \"Helvetica Neue\", Helvetica, Arial, sans-serif");
        ctx.setLetterSpacing(8.0f);
        ctx.fillText("ROCKET POD", 98.0f, 60.0f);
        ctx.setLetterSpacing(0.0f);

        ctx.setFillStyle("#f3eee4");
        ctx.setFont("800 164px \"Helvetica Neue\", Helvetica, Arial, sans-serif");
        ctx.fillText("RP-01", 92.0f, 166.0f);
    }, true, true, "orbit-rp01-plaque");
}

Material* plaqueMaterial(TextureAsset* tex, const std::string& name) {
    return material(name)
        .color("#ffffff").roughness(0.50f).metallic(0.06f).clearcoat(0.20f).clearcoatRoughness(0.24f)
        .shadows(false, true).baseColor(tex).lodBias(1.0f).build();
}

Material* badgeMaterial(TextureAsset* tex, const std::string& name) {
    return material(name)
        .color("#ffffff").roughness(0.50f).metallic(0.0f).clearcoat(0.12f)
        .side("double").shadows(false, true).baseColor(tex).alphaTest(0.45f).lodBias(1.4f).build();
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

// Creased thermal-blanket foil. Metallic gold rendered with zero diffuse and a
// dark-space IBL reads as a flat orange sticker, so the facet texture and a
// slightly dielectric metal response give the blanket some warm body.
TextureAsset* goldFoilTexture() {
    return canvasTexture(512, 512, [](Canvas2D& ctx) {
        ctx.setFillStyle("#a9782d");
        ctx.fillRect(0, 0, 512, 512);
        const char* facets[] = {
            "rgba(255, 221, 142, 0.20)", "rgba(97, 61, 15, 0.25)",
            "rgba(226, 170, 70, 0.22)", "rgba(130, 84, 22, 0.20)",
            "rgba(247, 204, 113, 0.14)",
        };
        auto frac = [](float x) {
            x = std::fmod(x, 1.0f);
            return x < 0.0f ? x + 1.0f : x;
        };
        for (int i = 0; i < 78; i++) {
            const float x = frac(std::sin(float(i) * 12.9898f) * 43758.5453f) * 512.0f;
            const float y = frac(std::sin(float(i) * 78.233f + 1.7f) * 15371.1357f) * 512.0f;
            const float w = 44.0f + frac(std::sin(float(i) * 3.17f)) * 150.0f;
            const float h = 34.0f + frac(std::sin(float(i) * 9.11f + 2.0f)) * 100.0f;
            ctx.setFillStyle(facets[i % 5]);
            ctx.beginPath();
            ctx.moveTo(x, y);
            ctx.lineTo(x + w, y + h * 0.16f);
            ctx.lineTo(x + w * 0.80f, y + h);
            ctx.lineTo(x - w * 0.16f, y + h * 0.72f);
            ctx.closePath();
            ctx.fill();
        }
        ctx.setLineCap("round");
        for (int i = 0; i < 28; i++) {
            const float x = frac(std::sin(float(i) * 4.71f)) * 512.0f;
            const float y = frac(std::sin(float(i) * 6.43f + 0.9f)) * 512.0f;
            const float dx = frac(std::sin(float(i) * 2.33f)) * 90.0f - 45.0f;
            const float dy = frac(std::sin(float(i) * 5.59f)) * 120.0f - 60.0f;
            ctx.setStrokeStyle(i % 2 ? "rgba(255, 236, 184, 0.22)" : "rgba(64, 40, 8, 0.26)");
            ctx.setLineWidth(1.3f + float(i % 3) * 0.6f);
            ctx.beginPath();
            ctx.moveTo(x, y);
            ctx.lineTo(x + dx, y + dy);
            ctx.stroke();
        }
    }, true, true, "orbit-gold-foil");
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

// The shared procedural mask carries a dense cloud deck that works for the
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

// Reads one of the preloaded Earth canvases from the page. Returns null when
// the image failed to load, in which case the scene keeps the procedural globe.
TextureAsset* earthCanvasTexture(const char* key, bool srgb, const char* label) {
    const emscripten::val assets = emscripten::val::global("__earthAssets");
    if (assets.isUndefined() || assets.isNull()) return nullptr;
    const emscripten::val canvases = assets["canvases"];
    if (canvases.isUndefined() || canvases.isNull()) return nullptr;
    emscripten::val canvas = canvases[key];
    if (canvas.isUndefined() || canvas.isNull()) return nullptr;
    Canvas2D source(canvas);
    return textureFromCanvas(source, srgb, true, label);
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
    Material* frame = nullptr;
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
        .color("#e2dccf").roughness(0.38f).metallic(0.04f).clearcoat(0.42f).clearcoatRoughness(0.18f)
        .detail(0.22f, 2.1f).build();
    m.module = material("orbit-service-white")
        .color("#c2c6c8").roughness(0.46f).metallic(0.16f).clearcoat(0.26f).clearcoatRoughness(0.24f)
        .detail(0.30f, 1.7f).build();
    m.metal = material("orbit-machined-metal")
        .color("#8b929c").roughness(0.33f).metallic(0.90f).clearcoat(0.15f)
        .detail(0.14f, 4.0f).build();
    m.dark = material("orbit-graphite")
        .color("#1c2128").roughness(0.41f).metallic(0.72f).detail(0.12f, 6.0f).build();
    m.frame = material("orbit-window-frame")
        .color("#59636f").roughness(0.38f).metallic(0.66f).clearcoat(0.25f).clearcoatRoughness(0.2f).build();
    m.glass = material("orbit-window-glass")
        .color("#07111c").roughness(0.05f).metallic(0.38f).clearcoat(0.94f).clearcoatRoughness(0.035f)
        .emissive("#6f9bd8").emissiveIntensity(0.07f).build();
    m.gold = material("orbit-gold-foil")
        .color("#ffffff").roughness(0.41f).metallic(0.42f).clearcoat(0.14f).detail(0.62f, 5.0f)
        .baseColor(goldFoilTexture()).build();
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
    std::vector<Mesh*> podMeshes = parts.finish(podRoot, "orbit-pod-", true);
    (void)podMeshes;

    // "RP-01" is a painted opaque nameplate; the emblem uses an alpha-cutout
    // badge. Neither one goes through the transparent blend pass, so the
    // lettering stays locked to the hull while the camera moves.
    TextureAsset* rp01 = plaqueTexture();
    Mesh* label = new Mesh(
        new Geometry(curvedDecalGeometry(SM_R, 0.93f, 0.84f, -0.55f, -0.18f, 40, 0.020f)),
        plaqueMaterial(rp01, "orbit-decal-rp01"), "orbit-pod-decal-rp01", false, true, true);
    podRoot->add(label);

    TextureAsset* emblem = emblemTexture();
    Mesh* badge = new Mesh(
        new Geometry(curvedDecalGeometry(SM_R, 2.42f, 0.44f, -0.34f, 0.22f, 26, 0.020f)),
        badgeMaterial(emblem, "orbit-decal-emblem"), "orbit-pod-decal-emblem", false, true, true);
    podRoot->add(badge);

    // Always-on red strobe on the mast. The scene update pulses its emissive.
    Mesh* strobe = new Mesh(new Geometry(sphereGeometry(0.072f, 20, 12)), m.beacon,
                            "orbit-pod-strobe", false, false, true);
    strobe->position = {0.645f, 3.205f, 0.10f};
    podRoot->add(strobe);
}

// Additive vacuum plume: a compact blue-white core inside a wide, faint
// expansion cone. The node starts hidden and the controller scales it with
// throttle; both meshes are dynamic so they follow the pod's attitude.
Node* buildEngineFlame(Node* podRoot) {
    Material* hot = material("orbit-engine-flame-hot")
        .shader("flame").color("#e8f4ff").emissive("#c2e2ff").emissiveIntensity(22.0f)
        .transparent(true).opacity(0.92f).shadows(false, false).side("double").build();
    Material* outer = material("orbit-engine-flame-outer")
        .shader("flame").color("#8fc4ff").emissive("#5c9dff").emissiveIntensity(5.0f)
        .transparent(true).opacity(0.30f).shadows(false, false).side("double").build();

    Node* node = new Node("orbit-engine-flame");
    const float outerR = 0.95f, outerL = 4.2f, hotR = 0.48f, hotL = 2.3f;
    const std::vector<Vec2> outerProfile = {
        {outerR * 0.92f, 0.0f}, {outerR * 1.22f, -outerL * 0.12f},
        {outerR * 1.62f, -outerL * 0.36f}, {outerR * 1.42f, -outerL * 0.68f},
        {outerR * 0.46f, -outerL * 0.92f}, {0.05f, -outerL},
    };
    const std::vector<Vec2> hotProfile = {
        {hotR * 0.86f, 0.0f}, {hotR * 1.14f, -hotL * 0.18f},
        {hotR * 1.02f, -hotL * 0.48f}, {hotR * 0.50f, -hotL * 0.78f},
        {0.04f, -hotL},
    };
    Mesh* outerMesh = new Mesh(new Geometry(latheGeometry(outerProfile, 32)), outer,
                               "orbit-engine-flame-outer", false, false, true);
    Mesh* hotMesh = new Mesh(new Geometry(latheGeometry(hotProfile, 24)), hot,
                             "orbit-engine-flame-hot", false, false, true);
    node->add(outerMesh);
    node->add(hotMesh);
    node->position = {0.0f, -3.48f, 0.0f};
    node->visible = false;
    podRoot->add(node);
    return node;
}

} // namespace

const std::vector<CameraPreset>& orbitCameraPresets() {
    static const std::vector<CameraPreset> presets = {
        {"orbit", "Orbit", "EARTH · LOW ORBIT", "Rocket Pod in Orbit", "40 KM · STABLE ORBIT",
         "A crewed rocket pod keeps station 40 kilometres above Earth, its ceramic capsule, gold-foil service module and vacuum engine turned toward the sun.",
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
        {"planet", "Planet", "EARTH · LOW-ORBIT VIEW", "Earth from Low Orbit", "DAYSIDE · WEATHER",
         "The globe turns under the pod: real coastlines, weather systems and the lights of the night side beyond the terminator.",
         {18.0f, ORBIT_ALTITUDE + 25.0f, 21.0f}, {0.0f, ORBIT_ALTITUDE + 0.15f, 0.0f}, 47.0f,
         {0.008f, 0.005f, 0.035f}},
        {"terminator", "Terminator", "SHADOW SIDE · ORBITAL DAWN", "Terminator Pass", "CITY LIGHTS · ORBIT NIGHT",
         "The pod crosses the terminator, city lights waking beneath broken cloud as the blue limb fades into the stars.",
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
    scene->sky.directIntensity = 7.6f;
    scene->sky.skyIntensity = 0.032f;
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
    scene->sky.starIntensity = 1.95f;

    scene->fog.density = 0.0f;
    scene->fog.heightFalloff = 0.0005f;
    scene->fog.maxOpacity = 0.0f;
    scene->fog.sunScatter = 0.0f;
    scene->fog.color = {0.02f, 0.03f, 0.05f};

    scene->post.exposure = 0.82f;
    scene->post.bloomIntensity = 0.56f;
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

    // ---- The turning Earth globe -----------------------------------------
    PlanetHandles planet = buildNeridPlanet(scene, true);
    Node* planetRoot = planet.root;
    Mesh* surface = dynamic_cast<Mesh*>(planet.surface);
    Mesh* atmosphere = dynamic_cast<Mesh*>(planet.atmosphere);

    TextureAsset* earthDay = earthCanvasTexture("day", true, "earth-day-nasa");
    TextureAsset* earthClouds = earthCanvasTexture("clouds", false, "earth-clouds");
    TextureAsset* earthNight = earthCanvasTexture("night", true, "earth-night");
    const bool realEarth = earthDay && earthClouds && earthNight;

    if (surface && surface->material) {
        if (realEarth) {
            surface->material = material("orbit-earth")
                .shader("planet").color("#ffffff").roughness(0.8f).metallic(0.0f)
                .shadows(false, false)
                .params(PLANET_RADIUS, 1.0f, 0.00018f, 1.0f)
                .baseColor(earthDay).normalMap(earthClouds).ormMap(earthNight)
                .build();
            // The image pixels now live in wasm-side TextureAssets; release the
            // page canvases so the 4096 map is not held twice.
            EM_ASM({ try { if (window.__earthAssets) window.__earthAssets.canvases = null; } catch (_) {} });
        } else {
            surface->material->color = {0.68f, 0.72f, 0.78f};
            TextureAsset* thinMask = clearOrbitClouds(surface->material->textures[TextureEmissive]);
            if (thinMask) surface->material->textures[TextureEmissive] = thinMask;
        }
    }

    // Spin the globe around its geographic pole rather than around the world
    // up axis. The tilt puts the Sahara and Mediterranean under the pod at
    // start-up, with Europe toward the horizon. The surface and atmosphere
    // meshes are moved under this tilt/spin pair and stay centred on the
    // planet's centre at y = -PLANET_RADIUS.
    Node* earthTilt = new Node("orbit-earth-tilt");
    Node* earthSpin = new Node("orbit-earth-spin");
    if (planetRoot && surface && atmosphere) {
        planetRoot->rotation = {0.0f, 0.0f, 0.0f};
        earthTilt->position = {0.0f, -PLANET_RADIUS, 0.0f};
        earthTilt->rotation = {EARTH_TILT - PI / 2.0f, 0.0f, 0.0f};
        earthSpin->rotation = {0.0f, EARTH_SPIN_START, 0.0f};
        planetRoot->remove(surface);
        planetRoot->remove(atmosphere);
        surface->position = {0.0f, 0.0f, 0.0f};
        surface->rotation = {0.0f, 0.0f, 0.0f};
        atmosphere->position = {0.0f, 0.0f, 0.0f};
        atmosphere->rotation = {0.0f, 0.0f, 0.0f};
        earthSpin->add(surface);
        earthSpin->add(atmosphere);
        earthTilt->add(earthSpin);
        planetRoot->add(earthTilt);
        surface->dynamic = true;
        // The shared 70 km additive shell is sized for the high-altitude flight
        // hand-off. Seen from low orbit it reads as a second blue disc hovering
        // above the globe, so the planet shader's own limb haze is the airglow.
        atmosphere->visible = false;
    }

    // ---- The rocket pod ---------------------------------------------------
    PodMaterials pm = buildPodMaterials();
    Node* podRoot = new Node("orbit-pod");
    podRoot->position = {0.0f, ORBIT_ALTITUDE, 0.0f};
    podRoot->rotation = {0.045f, POD_YAW_START, -0.02f};
    scene->add(podRoot);
    buildPod(podRoot, pm);
    Node* engineFlame = buildEngineFlame(podRoot);

    // A cool planet-shine fill under the pod keeps the shaded service module
    // and nozzle readable without flattening the single-sun key light.
    scene->addPointLight(PointLight{"orbit-planetshine", {1.5f, ORBIT_ALTITUDE - 8.0f, 4.0f},
                                    colorHex("#6f8fd4"), 70.0f, 30.0f});
    scene->addPointLight(PointLight{"orbit-rim", {-5.0f, ORBIT_ALTITUDE + 2.5f, -3.0f},
                                    colorHex("#ffb377"), 9.0f, 20.0f});
    const int engineLightIndex = int(scene->pointLights.size());
    scene->addPointLight(PointLight{"orbit-engine", {0.0f, ORBIT_ALTITUDE - 4.0f, 0.0f},
                                    colorHex("#b9d4ff"), 0.0f, 18.0f});

    // Tight self-shadow bounds: a pod-sized sun map gives crisp contact
    // shadows on the capsule, tanks and solar-wing roots. The large default
    // padding is meant for the launch complex, not a ten-metre vehicle.
    scene->shadowBounds.min = {-5.5f, ORBIT_ALTITUDE - 3.9f, -2.2f};
    scene->shadowBounds.max = {5.5f, ORBIT_ALTITUDE + 3.8f, 2.2f};
    scene->shadowPadXZ = 1.4f;
    scene->shadowPadY = 1.2f;
    scene->hasShadowBounds = true;

    const CameraPreset& hero = orbitCameraPresets()[0];
    scene->camera.setPose(hero.position, hero.target, hero.fovY);

    OrbitWorld* world = new OrbitWorld();
    world->scene = scene;
    world->planet = planet;
    world->planetRoot = planetRoot;
    world->podRoot = podRoot;
    world->earthSpin = earthSpin;
    world->engineFlame = engineFlame;
    world->engineLightIndex = engineLightIndex;
    world->beaconMaterial = pm.beacon;

    world->controller = new OrbitPodController(world);
    OrbitPodController* controller = world->controller;

    Material* beacon = pm.beacon;
    scene->onUpdate = [controller, beacon](float dt, float t) {
        if (controller) controller->update(dt);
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

namespace {

Quat orbitRotateByBodyOmega(const Quat& q, const Vec3& omega, float h) {
    const float half = h * 0.5f;
    const Quat dq = quatMultiply(q, Quat{omega.x * half, omega.y * half, omega.z * half, 0.0f});
    return quatNormalize(Quat{q.x + dq.x, q.y + dq.y, q.z + dq.z, q.w + dq.w});
}

Quat quatFromEulerYXZ(const Vec3& euler) {
    const Quat qy = quatFromAxisAngle({0.0f, 1.0f, 0.0f}, euler.y);
    const Quat qx = quatFromAxisAngle({1.0f, 0.0f, 0.0f}, euler.x);
    const Quat qz = quatFromAxisAngle({0.0f, 0.0f, 1.0f}, euler.z);
    return quatNormalize(quatMultiply(quatMultiply(qy, qx), qz));
}

} // namespace

// ---------------------------------------------------------------------------
// Orbit pod controller
// ---------------------------------------------------------------------------

OrbitPodController::OrbitPodController(OrbitWorld* world)
    : world_(world),
      scene_(world ? world->scene : nullptr),
      podRoot_(world ? world->podRoot : nullptr),
      earthSpin_(world ? world->earthSpin : nullptr),
      flame_(world ? world->engineFlame : nullptr),
      engineLightIndex_(world ? world->engineLightIndex : -1) {
    dryMass_ = ORBIT_DRY_MASS;
    initialPropellant_ = ORBIT_PROPELLANT;
    resetOrbitState();
    if (flame_) flame_->visible = false;
}

void OrbitPodController::setEventCallback(std::function<void(const OrbitEvent&)> cb) {
    onEvent_ = std::move(cb);
}

void OrbitPodController::emit(const std::string& type, const std::string& title,
                              const std::string& detail) {
    if (onEvent_) onEvent_(OrbitEvent{type, title, detail});
}

void OrbitPodController::clearControls() {
    controls_ = Controls{};
}

void OrbitPodController::resetOrbitState() {
    r_ = PLANET_RADIUS + ORBIT_ALTITUDE;
    vr_ = 0.0f;
    vt_ = std::sqrt(ORBIT_MU / r_);
    theta_ = 0.0f;
    missionTime_ = 0.0f;
    throttle_ = 1.0f;
    engineOn_ = false;
    propellant_ = initialPropellant_;
    sasOn_ = true;
    sasMode_ = 1;
    rcsOn_ = false;
    warpIndex_ = 0;
    burnLevel_ = 0.0f;
    lowPropellantWarned_ = false;
    clearControls();
}

void OrbitPodController::resetOrbit() {
    if (!active_) return;
    resetOrbitState();
    emit("orbit", "ORBIT RESET", "Circular 40 km orbit and full propellant restored");
}

void OrbitPodController::setActive(bool on) {
    if (on == active_) return;
    if (on) {
        if (podRoot_) {
            // Continue from the decorative pose the camera last saw instead of
            // snapping to a new attitude when control is taken.
            q_ = quatFromEulerYXZ(podRoot_->rotation);
        } else {
            q_ = quatIdentity();
        }
        omega_ = {0.0f, 0.0f, 0.0f};
        clearControls();
        throttle_ = 1.0f;
        engineOn_ = false;
        warpIndex_ = 0;
        rcsOn_ = false;
        sasOn_ = true;
        sasMode_ = 1;
        burnLevel_ = 0.0f;
        active_ = true;
        if (flame_) flame_->visible = false;
        if (scene_ && engineLightIndex_ >= 0 && engineLightIndex_ < int(scene_->pointLights.size())) {
            scene_->pointLights[size_t(engineLightIndex_)].intensity = 0.0f;
        }
    } else {
        active_ = false;
        engineOn_ = false;
        warpIndex_ = 0;
        omega_ = {0.0f, 0.0f, 0.0f};
        clearControls();
        burnLevel_ = 0.0f;
        if (flame_) flame_->visible = false;
        if (scene_ && engineLightIndex_ >= 0 && engineLightIndex_ < int(scene_->pointLights.size())) {
            scene_->pointLights[size_t(engineLightIndex_)].intensity = 0.0f;
        }
        if (podRoot_) {
            podRoot_->hasQuaternion = false;
            podRoot_->position = {0.0f, altitude(), 0.0f};
            podRoot_->rotation = {0.045f, POD_YAW_START + idleTime_ * POD_YAW_RATE,
                                  -0.02f + std::sin(idleTime_ * 0.23f) * 0.005f};
        }
        if (earthSpin_) earthSpin_->rotation.y = EARTH_SPIN_START + earthPhase_;
    }
}

void OrbitPodController::setAttitudeInput(float pitch, float yaw, float roll) {
    controls_.pitch = clampf(pitch, -1.0f, 1.0f);
    controls_.yaw = clampf(yaw, -1.0f, 1.0f);
    controls_.roll = clampf(roll, -1.0f, 1.0f);
}

void OrbitPodController::setThrottleInput(bool up, bool down) {
    controls_.throttleUp = up;
    controls_.throttleDown = down;
}

void OrbitPodController::setTranslateInput(float forward, float right, float up) {
    controls_.forward = clampf(forward, -1.0f, 1.0f);
    controls_.right = clampf(right, -1.0f, 1.0f);
    controls_.up = clampf(up, -1.0f, 1.0f);
}

void OrbitPodController::setThrottle(float value) {
    throttle_ = clampf(value, 0.0f, 1.0f);
}

void OrbitPodController::toggleEngine() {
    if (!active_) return;
    if (engineOn_) {
        engineOn_ = false;
        emit("cut", "MAIN ENGINE CUTOFF", "RP-01 coasting on its current orbit");
        return;
    }
    if (propellant_ <= 0.01f) {
        emit("warn", "PROPELLANT DEPLETED", "Reset the orbit to refuel the main engine");
        return;
    }
    if (throttle_ <= 0.01f) throttle_ = 1.0f;
    engineOn_ = true;
    warpIndex_ = 0;
    const int pct = int(std::floor(throttle_ * 100.0f + 0.5f));
    emit("burn", "MAIN ENGINE IGNITION",
         "Throttle " + std::to_string(pct) + "%" + " \xC2\xB7 " + std::string(sasModeLabel()));
}

void OrbitPodController::toggleSas() {
    sasOn_ = !sasOn_;
    emit("sas", std::string("SAS ") + (sasOn_ ? "ON" : "OFF"), sasOn_ ? sasModeLabel() : "");
}

void OrbitPodController::cycleSasMode() {
    sasMode_ = (sasMode_ + 1) % 5;
    sasOn_ = true;
    emit("sas", std::string("SAS \xC2\xB7 ") + sasModeLabel(), "");
}

void OrbitPodController::toggleRcs() {
    rcsOn_ = !rcsOn_;
    emit("rcs", std::string("RCS ") + (rcsOn_ ? "ON" : "OFF"),
         rcsOn_ ? "Arrow keys translate RP-01" : "");
}

float OrbitPodController::timeWarp() const {
    if (warpIndex_ < 0) return ORBIT_WARP_STEPS[0];
    if (warpIndex_ >= ORBIT_WARP_COUNT) return ORBIT_WARP_STEPS[ORBIT_WARP_COUNT - 1];
    return ORBIT_WARP_STEPS[warpIndex_];
}

void OrbitPodController::stepTimeWarp(int direction) {
    if (!active_ || direction == 0) return;
    if (direction > 0 && engineOn_ && throttle_ > 0.002f) {
        emit("warp", "CUT ENGINE TO WARP", "Main engine must be off before accelerating orbit time");
        return;
    }
    const int next = std::max(0, std::min(ORBIT_WARP_COUNT - 1, warpIndex_ + (direction > 0 ? 1 : -1)));
    if (next == warpIndex_) return;
    warpIndex_ = next;
    const int warp = int(std::floor(timeWarp() + 0.5f));
    emit("warp", "TIME WARP \xC3\x97" + std::to_string(warp),
         "Orbital time acceleration; attitude control stays real-time");
}

float OrbitPodController::altitude() const { return r_ - PLANET_RADIUS; }

float OrbitPodController::speed() const {
    return std::sqrt(vr_ * vr_ + vt_ * vt_);
}

float OrbitPodController::propellantFraction() const {
    if (initialPropellant_ <= 0.0f) return 0.0f;
    return clampf(propellant_ / initialPropellant_, 0.0f, 1.0f);
}

const char* OrbitPodController::sasModeLabel() const {
    return ORBIT_SAS_LABELS[(sasMode_ >= 0 && sasMode_ < 5) ? sasMode_ : 0];
}

float OrbitPodController::thrustAcceleration() const {
    if (!active_ || !engineOn_ || throttle_ <= 0.002f || propellant_ <= 0.0f) return 0.0f;
    return ORBIT_ENGINE_THRUST * throttle_ / std::max(dryMass_ + propellant_, 1.0f);
}

OrbitPodController::Elements OrbitPodController::elements() const {
    Elements e;
    const float rr = std::max(r_, 1.0f);
    const float v2 = vr_ * vr_ + vt_ * vt_;
    const float energy = 0.5f * v2 - ORBIT_MU / rr;
    if (energy >= -1e-4f) {
        e.bound = false;
        e.eccentricity = 1.0f;
        e.semiMajor = 0.0f;
        e.apoapsisRadius = 0.0f;
        e.periapsisRadius = rr;
        e.period = 0.0f;
        return e;
    }
    const float h = rr * vt_;
    e.bound = true;
    e.semiMajor = -ORBIT_MU / (2.0f * energy);
    const float eccSq = 1.0f + 2.0f * energy * h * h / (ORBIT_MU * ORBIT_MU);
    e.eccentricity = std::sqrt(std::max(0.0f, eccSq));
    e.apoapsisRadius = e.semiMajor * (1.0f + e.eccentricity);
    e.periapsisRadius = e.semiMajor * (1.0f - e.eccentricity);
    e.period = TAU * std::sqrt(e.semiMajor * e.semiMajor * e.semiMajor / ORBIT_MU);
    return e;
}

bool OrbitPodController::orbitBound() const { return elements().bound; }

float OrbitPodController::apoapsisAltitude() const {
    const Elements e = elements();
    return e.bound ? e.apoapsisRadius - PLANET_RADIUS : 0.0f;
}

float OrbitPodController::periapsisAltitude() const {
    const Elements e = elements();
    return e.periapsisRadius - PLANET_RADIUS;
}

float OrbitPodController::orbitalPeriod() const {
    const Elements e = elements();
    return e.bound ? e.period : 0.0f;
}

NavballState OrbitPodController::navballState() const {
    NavballState out;
    out.q = q_;
    // RP-01's orbital plane uses +X for prograde and +Y for radial out. The
    // navball's prograde marker therefore aligns with the SAS PROGRADE target.
    out.velocity = {vt_, vr_, 0.0f};
    out.speed = speed();
    out.sasOn = sasOn_;
    out.sasMode = sasMode_;
    out.altitude = altitude();
    out.launched = true;
    out.crashed = false;
    return out;
}

FlightAttitude OrbitPodController::attitudeInfo() const {
    FlightAttitude out;
    const Vec3 nose = quatRotate(q_, Vec3{0.0f, 1.0f, 0.0f});
    const float h = std::hypot(nose.x, nose.z);
    out.nose = nose;
    out.pitchDeg = std::asin(clampf(nose.y, -1.0f, 1.0f)) * 180.0f / PI;
    if (h > 0.02f) {
        const float heading = std::atan2(nose.x, -nose.z) * 180.0f / PI;
        out.headingDeg = std::fmod(heading + 360.0f, 360.0f);
        out.hasHeading = true;
    }
    return out;
}

bool OrbitPodController::sasTarget(Vec3* out) const {
    const float sp = speed();
    if (sasMode_ == 1 || sasMode_ == 2) {
        if (sp < 5.0f) return false;
        const Vec3 prograde = {vt_ / sp, vr_ / sp, 0.0f};
        if (out) *out = sasMode_ == 1 ? prograde : v3Scale(prograde, -1.0f);
        return true;
    }
    if (sasMode_ == 3) {
        if (out) *out = Vec3{0.0f, 1.0f, 0.0f};
        return true;
    }
    if (sasMode_ == 4) {
        if (out) *out = Vec3{0.0f, -1.0f, 0.0f};
        return true;
    }
    return false;
}

void OrbitPodController::updateAttitude(float h) {
    if (h <= 0.0f) return;
    const float auth = rcsOn_ ? 1.15f : 1.0f;
    const float manual = std::fabs(controls_.pitch) + std::fabs(controls_.yaw) +
                         std::fabs(controls_.roll);
    if (!sasOn_) {
        const float tx = controls_.pitch * ORBIT_PITCH_ACCEL * auth;
        const float ty = controls_.roll * ORBIT_ROLL_ACCEL * auth;
        const float tz = -controls_.yaw * ORBIT_YAW_ACCEL * auth;
        const float d = std::exp(-ORBIT_MANUAL_DAMPING * h);
        omega_ = Vec3{omega_.x * d + tx * (1.0f - d) / ORBIT_MANUAL_DAMPING,
                      omega_.y * d + ty * (1.0f - d) / ORBIT_MANUAL_DAMPING,
                      omega_.z * d + tz * (1.0f - d) / ORBIT_MANUAL_DAMPING};
    } else if (manual > 0.001f) {
        // Manual input temporarily overrides a directional SAS hold; releasing
        // the keys lets SAS re-acquire prograde/retrograde/radial.
        const Vec3 target = {controls_.pitch * ORBIT_PITCH_RATE * auth,
                             controls_.roll * ORBIT_ROLL_RATE * auth,
                             -controls_.yaw * ORBIT_YAW_RATE * auth};
        const float k = 1.0f - std::exp(-ORBIT_SAS_RESPONSE * auth * h);
        omega_ = Vec3{lerpf(omega_.x, target.x, k), lerpf(omega_.y, target.y, k),
                      lerpf(omega_.z, target.z, k)};
    } else if (sasMode_ == 0) {
        const float k = 1.0f - std::exp(-ORBIT_SAS_RESPONSE * auth * h);
        omega_ = Vec3{lerpf(omega_.x, 0.0f, k), lerpf(omega_.y, 0.0f, k),
                      lerpf(omega_.z, 0.0f, k)};
    } else {
        Vec3 target;
        if (!sasTarget(&target)) {
            const float k = 1.0f - std::exp(-ORBIT_SAS_RESPONSE * 0.6f * h);
            omega_ = Vec3{lerpf(omega_.x, 0.0f, k), lerpf(omega_.y, 0.0f, k),
                          lerpf(omega_.z, 0.0f, k)};
        } else {
            const Vec3 nose = quatRotate(q_, Vec3{0.0f, 1.0f, 0.0f});
            const float dot = clampf(v3Dot(nose, target), -1.0f, 1.0f);
            const Vec3 cross = v3Cross(nose, target);
            const float sinv = v3Len(cross);
            const float angle = std::atan2(sinv, dot);
            Vec3 axis;
            if (sinv > 1e-4f) {
                axis = v3Scale(cross, 1.0f / sinv);
            } else if (dot > 0.0f) {
                axis = Vec3{1.0f, 0.0f, 0.0f};
            } else {
                axis = std::fabs(nose.x) < 0.8f ? v3Cross(nose, Vec3{1.0f, 0.0f, 0.0f})
                                                : v3Cross(nose, Vec3{0.0f, 0.0f, 1.0f});
                axis = v3Normalize(axis);
            }
            const Vec3 rotWorld = v3Scale(axis, angle);
            Vec3 desired = quatRotate(quatConjugate(q_), rotWorld);
            desired = v3Scale(desired, ORBIT_SAS_GAIN);
            const float mag = v3Len(desired);
            if (mag > ORBIT_SAS_MAX_RATE) desired = v3Scale(desired, ORBIT_SAS_MAX_RATE / mag);
            desired.y = 0.0f; // do not command roll in directional modes
            const float k = 1.0f - std::exp(-ORBIT_SAS_RESPONSE * auth * h);
            omega_ = Vec3{lerpf(omega_.x, desired.x, k), lerpf(omega_.y, desired.y * 0.4f, k),
                          lerpf(omega_.z, desired.z, k)};
        }
    }
    q_ = orbitRotateByBodyOmega(q_, omega_, h);
}

bool OrbitPodController::integrateOrbit(float h, float radialAccel, float tangentialAccel) {
    struct State {
        float r, vr, vt, theta;
    };
    const auto deriv = [&](const State& s, float out[4]) {
        out[0] = s.vr;
        out[1] = s.vt * s.vt / s.r - ORBIT_MU / (s.r * s.r) + radialAccel;
        out[2] = -s.vr * s.vt / s.r + tangentialAccel;
        out[3] = s.vt / s.r;
    };
    const State s0{r_, vr_, vt_, theta_};
    float k1[4], k2[4], k3[4], k4[4];
    deriv(s0, k1);
    const State s1{s0.r + h * 0.5f * k1[0], s0.vr + h * 0.5f * k1[1],
                   s0.vt + h * 0.5f * k1[2], s0.theta + h * 0.5f * k1[3]};
    deriv(s1, k2);
    const State s2{s0.r + h * 0.5f * k2[0], s0.vr + h * 0.5f * k2[1],
                   s0.vt + h * 0.5f * k2[2], s0.theta + h * 0.5f * k2[3]};
    deriv(s2, k3);
    const State s3{s0.r + h * k3[0], s0.vr + h * k3[1], s0.vt + h * k3[2], s0.theta + h * k3[3]};
    deriv(s3, k4);
    r_ = s0.r + h / 6.0f * (k1[0] + 2.0f * k2[0] + 2.0f * k3[0] + k4[0]);
    vr_ = s0.vr + h / 6.0f * (k1[1] + 2.0f * k2[1] + 2.0f * k3[1] + k4[1]);
    vt_ = s0.vt + h / 6.0f * (k1[2] + 2.0f * k2[2] + 2.0f * k3[2] + k4[2]);
    theta_ = s0.theta + h / 6.0f * (k1[3] + 2.0f * k2[3] + 2.0f * k3[3] + k4[3]);
    return r_ - PLANET_RADIUS >= ORBIT_MIN_SAFE_ALTITUDE;
}

void OrbitPodController::update(float dt) {
    if (!scene_ || !podRoot_) return;
    dt = std::min(std::max(dt, 0.0f), 0.1f);

    if (!active_) {
        idleTime_ += dt;
        earthPhase_ -= EARTH_SPIN_RATE * dt;
        if (earthSpin_) earthSpin_->rotation.y = EARTH_SPIN_START + earthPhase_;
        podRoot_->hasQuaternion = false;
        podRoot_->position = {0.0f, altitude(), 0.0f};
        podRoot_->rotation = {0.045f, POD_YAW_START + idleTime_ * POD_YAW_RATE,
                              -0.02f + std::sin(idleTime_ * 0.23f) * 0.005f};
        if (flame_) flame_->visible = false;
        if (engineLightIndex_ >= 0 && engineLightIndex_ < int(scene_->pointLights.size())) {
            scene_->pointLights[size_t(engineLightIndex_)].intensity = 0.0f;
        }
        burnLevel_ = 0.0f;
        return;
    }

    if (controls_.throttleUp) throttle_ = clampf(throttle_ + ORBIT_THROTTLE_RATE * dt, 0.0f, 1.0f);
    if (controls_.throttleDown) throttle_ = clampf(throttle_ - ORBIT_THROTTLE_RATE * dt, 0.0f, 1.0f);
    updateAttitude(dt);

    const bool translating = rcsOn_ && (std::fabs(controls_.forward) + std::fabs(controls_.right) +
                                        std::fabs(controls_.up)) > 0.01f;
    const bool burningNow = engineOn_ && throttle_ > 0.002f && propellant_ > 0.0f;
    if (burningNow || translating) warpIndex_ = 0;

    const float simDt = dt * timeWarp();
    const int steps = std::max(1, int(std::ceil(simDt / 0.5f)));
    const float h = simDt / float(steps);
    bool reboosted = false;
    bool emptied = false;

    for (int i = 0; i < steps; i++) {
        float engineAccel = 0.0f;
        if (engineOn_ && throttle_ > 0.002f && propellant_ > 0.0f) {
            const float massNow = dryMass_ + propellant_;
            const float thrust = ORBIT_ENGINE_THRUST * throttle_;
            engineAccel = thrust / std::max(massNow, 1.0f);
            const float mdot = thrust / (ORBIT_ENGINE_ISP * ORBIT_G0);
            const float burn = std::min(propellant_, mdot * h);
            propellant_ = std::max(0.0f, propellant_ - burn);
            if (propellant_ <= 0.0f) emptied = true;
        }
        const Vec3 nose = quatRotate(q_, Vec3{0.0f, 1.0f, 0.0f});
        float radialAccel = engineAccel * nose.y;
        float tangentialAccel = engineAccel * nose.x;
        if (rcsOn_) {
            Vec3 dir{controls_.right, controls_.forward, controls_.up};
            const float len = v3Len(dir);
            if (len > 0.01f) {
                dir = v3Scale(dir, 1.0f / len);
                const Vec3 worldDir = quatRotate(q_, dir);
                radialAccel += ORBIT_RCS_ACCEL * worldDir.y;
                tangentialAccel += ORBIT_RCS_ACCEL * worldDir.x;
            }
        }
        const float oldTheta = theta_;
        const bool safe = integrateOrbit(h, radialAccel, tangentialAccel);
        earthPhase_ -= (theta_ - oldTheta);
        theta_ = std::fmod(theta_, TAU);
        missionTime_ += h;
        if (!safe) {
            resetOrbitState();
            emit("reentry", "ORBIT DECAY", "Autopilot reboost \xC2\xB7 circular 40 km orbit restored");
            reboosted = true;
            break;
        }
    }

    if (!reboosted) {
        if (engineOn_ && (propellant_ <= 0.0f || emptied)) {
            propellant_ = 0.0f;
            engineOn_ = false;
            emit("warn", "PROPELLANT DEPLETED", "Main engine cutoff \xC2\xB7 reset the orbit to refuel");
        }
        if (!lowPropellantWarned_ && propellantFraction() > 0.0f && propellantFraction() <= 0.15f) {
            lowPropellantWarned_ = true;
            emit("warn", "LOW PROPELLANT", "Main engine propellant below 15%");
        }
    }

    updateVisuals(dt);
}

void OrbitPodController::updateVisuals(float dt) {
    if (!podRoot_) return;
    podRoot_->setQuaternion(q_);
    podRoot_->position = {0.0f, altitude(), 0.0f};
    if (earthSpin_) earthSpin_->rotation.y = EARTH_SPIN_START + earthPhase_;

    const float target = (active_ && engineOn_ && throttle_ > 0.002f && propellant_ > 0.0f) ? throttle_ : 0.0f;
    burnLevel_ += (target - burnLevel_) * (1.0f - std::exp(-7.0f * dt));
    if (std::fabs(target - burnLevel_) < 0.001f) burnLevel_ = target;

    if (flame_) {
        const float level = clampf(burnLevel_, 0.0f, 1.0f);
        flame_->visible = active_ && engineOn_ && propellant_ > 0.0f && level > 0.015f;
        const float radialScale = 0.82f + 0.18f * level;
        flame_->scale = {radialScale, 0.30f + 0.70f * level, radialScale};
    }
    if (engineLightIndex_ >= 0 && engineLightIndex_ < int(scene_->pointLights.size())) {
        PointLight& light = scene_->pointLights[size_t(engineLightIndex_)];
        const Vec3 nozzle = quatRotate(q_, Vec3{0.0f, -4.0f, 0.0f});
        light.position = {nozzle.x, altitude() + nozzle.y, nozzle.z};
        light.intensity = active_ ? 28.0f * clampf(burnLevel_, 0.0f, 1.0f) : 0.0f;
    }
}

} // namespace longascent
