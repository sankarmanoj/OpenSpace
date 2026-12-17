// Long Ascent — Meridian Launch Complex scene (C++ implementation).
// Everything is generated at runtime: terrain, ocean, launch pad, the Long Ascent 07
// heavy-lift vehicle, umbilical tower, tank farm, vehicles, signage, weather and lighting.
// World units are metres, Y is up.
#include "longascent/meridian.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace longascent {
namespace {

using namespace pookoo;

constexpr float TOWER_CENTER_X = -23.0f;
constexpr float TOWER_CENTER_Z = 4.0f;
constexpr float VIEW_THETA = 1.24f;

// CPU height field footprint sampled by the ocean shader for shoreline colour and foam.
constexpr float SHORE_X0 = -1800.0f;
constexpr float SHORE_Z0 = -2300.0f;
constexpr float SHORE_WIDTH = 3600.0f;
constexpr float SHORE_DEPTH = 3000.0f;
constexpr float SHORE_MIN_H = -22.0f;
constexpr float SHORE_MAX_H = 14.0f;
constexpr int SHORE_RESOLUTION = 512;

// ---------------------------------------------------------------------------
// Terrain model
// ---------------------------------------------------------------------------

const Noise2D nCoast = makeNoise2D(11);
const Noise2D nRollA = makeNoise2D(23);
const Noise2D nRollB = makeNoise2D(37);
const Noise2D nHill = makeNoise2D(41);
const Noise2D nRidge = makeNoise2D(53);
const Noise2D nDetail = makeNoise2D(67);

float coastZ(float x) {
    return -760.0f + 220.0f * std::sin(x * 0.0011f + 0.4f) + 100.0f * std::sin(x * 0.0026f + 1.7f) +
        150.0f * fbm2(nCoast, x * 0.00065f, 3.7f, 3);
}

float roadCorridor(float x, float z) {
    const float along = smoothstepf(38.0f, 52.0f, z) * (1.0f - smoothstepf(300.0f, 360.0f, z));
    return (1.0f - smoothstepf(5.0f, 22.0f, std::abs(x - roadCenterX(z)))) * along;
}

float ridgeNoise(float x, float z) {
    const float r = 1.0f - std::abs(fbm2(nRidge, x * 0.00085f, z * 0.00085f, 4));
    return r * r;
}

float gauss2(float x, float z, float sx, float sz) {
    return std::exp(-(x * x) / (2.0f * sx * sx) - (z * z) / (2.0f * sz * sz));
}

} // namespace

float roadCenterX(float z) {
    return 16.0f + std::max(0.0f, z - 46.0f) * 0.085f;
}

float terrainHeight(float x, float z) {
    const float cz = coastZ(x);
    const float inland = smoothstepf(-300.0f, 300.0f, z - cz);
    const float roll = 1.8f + 4.2f * fbm2(nRollA, x * 0.0024f, z * 0.0024f, 4) +
        1.5f * fbm2(nRollB, x * 0.0085f, z * 0.0085f, 4);
    const float ocean = -21.0f + 3.0f * fbm2(nRollB, x * 0.0018f, z * 0.0018f, 3);
    float h = lerpf(ocean, roll, inland);

    // Coastal headlands and inland hills; the launch site itself stays low.
    const float r = std::hypot(x, z - 30.0f);
    const float away = smoothstepf(520.0f, 1900.0f, r);
    const float hillMask = away * inland;
    const float big = ridgeNoise(x + 600.0f, z - 200.0f);
    const float flankMask = smoothstepf(420.0f, 1300.0f, std::abs(x + 40.0f));
    float hills = (big * 95.0f + 18.0f) * hillMask;
    hills += (ridgeNoise(x * 1.3f - 300.0f, z * 1.3f + 500.0f) * 70.0f + 10.0f) * flankMask * inland;
    h += hills;

    // Rolling foothills and wind-carved swales on the coastal plain.
    const float rr = std::hypot(x, z);
    const float plainMask = smoothstepf(210.0f, 640.0f, rr) * inland;
    const float rolling = 2.8f + 9.0f * (0.5f + 0.5f * fbm2(nRollA, x * 0.00165f, z * 0.00165f, 4)) +
        2.2f * fbm2(nDetail, x * 0.0072f, z * 0.0072f, 3);
    const float wrinkle = 1.0f - std::abs(fbm2(nRidge, x * 0.0039f + 210.0f, z * 0.0039f - 90.0f, 3));
    h += plainMask * (rolling + (wrinkle - 0.56f) * 5.0f);

    // A berm of dunes between the apron and the plain.
    const float dune = smoothstepf(170.0f, 470.0f, rr) * (1.0f - smoothstepf(380.0f, 1050.0f, rr));
    h += dune * (0.7f + 1.7f * fbm2(nDetail, x * 0.026f, z * 0.026f, 3));

    // Two rocky headlands frame the bay, with a few islands out toward the horizon.
    const float headEast = gauss2(x - 560.0f, z + 600.0f, 230.0f, 200.0f);
    h += headEast * (30.0f + 14.0f * ridgeNoise(x + 900.0f, z - 700.0f) + 5.0f * fbm2(nDetail, x * 0.011f, z * 0.011f, 3));
    const float headWest = gauss2(x + 760.0f, z + 620.0f, 250.0f, 190.0f);
    h += headWest * (20.0f + 10.0f * ridgeNoise(x - 500.0f, z - 300.0f) + 4.0f * fbm2(nDetail, x * 0.012f, z * 0.012f, 3));
    const float islandA = gauss2(x + 430.0f, z + 1620.0f, 130.0f, 105.0f);
    h += islandA * (38.0f + 16.0f * ridgeNoise(x + 200.0f, z + 400.0f) + 6.0f * fbm2(nDetail, x * 0.017f, z * 0.017f, 3));
    const float islandB = gauss2(x - 560.0f, z + 1850.0f, 165.0f, 125.0f);
    h += islandB * (48.0f + 20.0f * ridgeNoise(x + 1300.0f, z + 200.0f) + 7.0f * fbm2(nDetail, x * 0.015f, z * 0.015f, 3));
    const float islandC = gauss2(x + 1080.0f, z + 1320.0f, 90.0f, 75.0f);
    h += islandC * (30.0f + 12.0f * ridgeNoise(x, z + 900.0f) + 4.0f * fbm2(nDetail, x * 0.02f, z * 0.02f, 3));

    // Flatten the launch site and sink it just below the apron slab.
    const float flat = smoothstepf(150.0f, 360.0f, rr);
    h = lerpf(-0.055f, h, flat);
    // Carve a gentle service-road corridor south of the pad.
    h = lerpf(h, -0.02f, roadCorridor(x, z));
    return h;
}

namespace {

// ---------------------------------------------------------------------------
// Small construction helpers
// ---------------------------------------------------------------------------

float octagonRadius(float theta, float circumradius) {
    const float apothem = circumradius * std::cos(PI / 8.0f);
    const float sector = PI / 4.0f;
    float d = std::fmod(theta, sector);
    if (d > sector / 2.0f) d -= sector;
    if (d < -sector / 2.0f) d += sector;
    return apothem / std::cos(d);
}

Geometry finalizePlain(Geometry g) {
    computeBoundsInPlace(g);
    return g;
}

Geometry discGeometry(float radius, int segments = 96) {
    Geometry g;
    g.positions = {0, 0, 0};
    g.normals = {0, 1, 0};
    g.uvs = {0.5f, 0.5f};
    g.tangents = {1, 0, 0, 1};
    for (int i = 0; i <= segments; i++) {
        const float a = (float(i) / float(segments)) * TAU;
        const float c = std::cos(a), s = std::sin(a);
        g.positions.insert(g.positions.end(), {c * radius, 0, s * radius});
        g.normals.insert(g.normals.end(), {0, 1, 0});
        g.uvs.insert(g.uvs.end(), {0.5f + c * 0.5f, 0.5f + s * 0.5f});
        g.tangents.insert(g.tangents.end(), {1, 0, 0, 1});
    }
    for (int i = 0; i < segments; i++) {
        g.indices.insert(g.indices.end(), {0, uint32_t(2 + i), uint32_t(1 + i)});
    }
    return g;
}

/** A striped road that follows a centre-line function. */
Geometry roadGeometry(float z0, float z1, float width, float step = 3.0f) {
    Geometry g;
    const int rows = int(std::ceil((z1 - z0) / step));
    for (int i = 0; i <= rows; i++) {
        const float z = lerpf(z0, z1, float(i) / float(rows));
        const float cx = roadCenterX(z);
        const float cx2 = roadCenterX(z + 0.5f);
        const Vec3 dir = v3Normalize({cx2 - cx, 0.0f, 0.5f});
        const Vec3 side{dir.z, 0.0f, -dir.x};
        for (int k = 0; k <= 1; k++) {
            const float w = (k == 0 ? -0.5f : 0.5f) * width;
            g.positions.insert(g.positions.end(), {cx + side.x * w, 0.0f, z + side.z * w});
            g.normals.insert(g.normals.end(), {0, 1, 0});
            g.uvs.insert(g.uvs.end(), {float(k), float(i) / float(rows) * 6.0f});
            g.tangents.insert(g.tangents.end(), {side.x, 0.0f, side.z, 1.0f});
        }
    }
    for (int i = 0; i < rows; i++) {
        const uint32_t a = uint32_t(i * 2), b = a + 2, c = a + 1, d = b + 1;
        g.indices.insert(g.indices.end(), {a, b, d, a, d, c});
    }
    return g;
}

Geometry groundDecalGeometry(const Vec3& center, float width, float depth, float yaw = 0.0f) {
    const float c = std::cos(yaw), s = std::sin(yaw);
    const float local[4][5] = {
        {-width / 2.0f, 0.0f, -depth / 2.0f, 0.0f, 0.0f},
        {width / 2.0f, 0.0f, -depth / 2.0f, 1.0f, 0.0f},
        {width / 2.0f, 0.0f, depth / 2.0f, 1.0f, 1.0f},
        {-width / 2.0f, 0.0f, depth / 2.0f, 0.0f, 1.0f},
    };
    Geometry g;
    for (const auto& l : local) {
        g.positions.insert(g.positions.end(), {center.x + l[0] * c + l[2] * s, center.y + l[1], center.z - l[0] * s + l[2] * c});
        g.normals.insert(g.normals.end(), {0, 1, 0});
        g.uvs.insert(g.uvs.end(), {l[3], l[4]});
        g.tangents.insert(g.tangents.end(), {c, 0.0f, -s, 1.0f});
    }
    g.indices = {0, 3, 2, 0, 2, 1};
    return g;
}

Geometry vaultGeometry(float length, float radius, int segments = 24) {
    Geometry g;
    for (int i = 0; i <= 1; i++) {
        const float x = (float(i) - 0.5f) * length;
        for (int j = 0; j <= segments; j++) {
            const float phi = (float(j) / float(segments)) * PI;
            const float sy = std::sin(phi), cz = std::cos(phi);
            g.positions.insert(g.positions.end(), {x, radius * sy, radius * cz});
            g.normals.insert(g.normals.end(), {0.0f, sy, cz});
            g.uvs.insert(g.uvs.end(), {float(i), float(j) / float(segments)});
            g.tangents.insert(g.tangents.end(), {0.0f, -cz, sy, 1.0f});
        }
    }
    const uint32_t stride = uint32_t(segments + 1);
    for (int j = 0; j < segments; j++) {
        const uint32_t a = uint32_t(j), b = stride + uint32_t(j), c = uint32_t(j + 1), d = stride + uint32_t(j + 1);
        g.indices.insert(g.indices.end(), {a, b, c, b, d, c});
    }
    return g;
}

Geometry vaultCapGeometry(float radius, int segments = 24, float sign = 1.0f) {
    Geometry g;
    g.positions = {0, 0, 0};
    g.normals = {sign, 0, 0};
    g.uvs = {0.5f, 0.5f};
    g.tangents = {0, 0, sign, 1};
    for (int j = 0; j <= segments; j++) {
        const float phi = (float(j) / float(segments)) * PI;
        g.positions.insert(g.positions.end(), {0.0f, std::sin(phi) * radius, std::cos(phi) * radius});
        g.normals.insert(g.normals.end(), {sign, 0.0f, 0.0f});
        g.uvs.insert(g.uvs.end(), {0.5f + std::cos(phi) * 0.5f, 0.5f + std::sin(phi) * 0.5f});
        g.tangents.insert(g.tangents.end(), {0.0f, 0.0f, sign, 1.0f});
    }
    for (int j = 0; j < segments; j++) {
        if (sign > 0) g.indices.insert(g.indices.end(), {0, uint32_t(j + 2), uint32_t(j + 1)});
        else g.indices.insert(g.indices.end(), {0, uint32_t(j + 1), uint32_t(j + 2)});
    }
    return g;
}

Geometry grassClumpGeometry(int planes = 3) {
    Geometry g;
    for (int p = 0; p < planes; p++) {
        const float a = (float(p) / float(planes)) * PI + 0.22f;
        const float rx = std::cos(a), rz = std::sin(a);
        const uint32_t base = uint32_t(g.positions.size() / 3);
        g.positions.insert(g.positions.end(), {
            -rx * 0.5f, 0.0f, -rz * 0.5f,
            rx * 0.5f, 0.0f, rz * 0.5f,
            rx * 0.5f, 1.0f, rz * 0.5f,
            -rx * 0.5f, 1.0f, -rz * 0.5f,
        });
        for (int k = 0; k < 4; k++) {
            g.normals.insert(g.normals.end(), {0, 1, 0});
            g.tangents.insert(g.tangents.end(), {1, 0, 0, 1});
        }
        g.uvs.insert(g.uvs.end(), {0, 1, 1, 1, 1, 0, 0, 0});
        g.indices.insert(g.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    g.bounds.min = {-0.5f, 0.0f, -0.5f};
    g.bounds.max = {0.5f, 1.0f, 0.5f};
    g.hasBounds = true;
    return g;
}

// ---------------------------------------------------------------------------
// Merging builder keyed by material, mirroring JS partMap()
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

    std::vector<Mesh*> finish(Node* container, const Vec3& base = {0.0f, 0.0f, 0.0f}, const std::string& prefix = "") {
        std::vector<Mesh*> meshes;
        for (auto& kv : map) {
            Material* mat = kv.first;
            MeshBuilder* builder = kv.second;
            Geometry* geo = new Geometry(builder->build());
            Mesh* mesh = new Mesh(geo, mat, prefix + mat->name, mat->castShadow, true);
            mesh->position = base;
            container->add(mesh);
            meshes.push_back(mesh);
            delete builder;
        }
        map.clear();
        return meshes;
    }

    std::vector<Mesh*> finish(Scene* scene, const Vec3& base = {0.0f, 0.0f, 0.0f}, const std::string& prefix = "") {
        return finish(&scene->root, base, prefix);
    }
};

Mesh* addDecal(Node* parent, const std::string& name, const Geometry& geometry, Material* mat,
               const Vec3& base = {0.0f, 0.0f, 0.0f}) {
    Mesh* mesh = new Mesh(new Geometry(geometry), mat, name, false, true);
    mesh->position = base;
    parent->add(mesh);
    return mesh;
}

Mesh* addDecal(Scene* scene, const std::string& name, const Geometry& geometry, Material* mat,
               const Vec3& base = {0.0f, 0.0f, 0.0f}) {
    return addDecal(&scene->root, name, geometry, mat, base);
}

Material* decalMaterial(TextureAsset* asset, const std::string& name, const std::string& color = "#ffffff",
                        float roughness = 0.42f, float clearcoat = 0.25f, float opacity = 1.0f,
                        float lodBias = 1.6f) {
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

Material* lampMaterial(const std::string& name, const std::string& hex, float intensity,
                       const std::string& colorHexValue = "#1a130c") {
    return material(name)
        .color(colorHexValue)
        .roughness(0.35f)
        .metallic(0.1f)
        .emissive(hex)
        .emissiveIntensity(intensity)
        .detail(0.1f, 8.0f)
        .build();
}

/** A fitted, tracked alpha texture. Text fills the requested area without distortion. */
struct FitOpts {
    int width = 1024;
    int height = 384;
    std::string fill = "#0e1622";
    float fitW = 0.92f;
    float fitH = 0.82f;
    float tracking = 0.0f;
    int weight = 900;
    std::string family = "\"Helvetica Neue\", Helvetica, Arial, sans-serif";
    bool bleed = true;
    std::string stroke = "";
    float strokeWidth = 0.0f;
};

std::vector<std::string> splitCodepoints(const std::string& text) {
    std::vector<std::string> out;
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        size_t len = c < 0x80 ? 1 : (c < 0xE0 ? 2 : (c < 0xF0 ? 3 : 4));
        len = std::min(len, text.size() - i);
        out.push_back(text.substr(i, len));
        i += len;
    }
    return out;
}

TextureAsset* fittedText(const std::string& text, const FitOpts& o = FitOpts{}) {
    // Render large on a scratch canvas, then scale to fit the destination.
    const int fontPx = 300;
    const std::string font = std::to_string(o.weight) + " " + std::to_string(fontPx) + "px " + o.family;

    Canvas2D measureCtx(8, 8);
    measureCtx.setFont(font);
    const std::vector<std::string> chars = splitCodepoints(text);
    std::vector<float> widths;
    float total = 0.0f;
    for (const auto& ch : chars) {
        const float w = measureCtx.measureTextWidth(ch);
        widths.push_back(w);
        total += w;
    }
    if (!chars.empty()) total += o.tracking * float(chars.size() - 1);

    Canvas2D probe(int(std::ceil(total + 120.0f)), 520);
    probe.setFont(font);
    probe.setFillStyle(o.fill);
    probe.setStrokeStyle(o.stroke.empty() ? o.fill : o.stroke);
    probe.setLineWidth(o.strokeWidth);
    probe.setLineJoin("round");
    probe.setTextBaseline("alphabetic");
    float x = 60.0f;
    for (size_t i = 0; i < chars.size(); i++) {
        if (o.strokeWidth > 0) probe.strokeText(chars[i], x, 380.0f);
        probe.fillText(chars[i], x, 380.0f);
        x += widths[i] + o.tracking;
    }

    TextureAsset* asset = canvasTexture(o.width, o.height, [&](Canvas2D& ctx) {
        const float targetW = o.width * o.fitW;
        const float targetH = o.height * o.fitH;
        // visible text extent: width `total`, cap height roughly 0.74 * fontPx.
        const float s = std::min(targetW / total, targetH / (fontPx * 0.75f));
        ctx.save();
        ctx.setImageSmoothingEnabled(true);
        ctx.setImageSmoothingQuality("high");
        ctx.translate(o.width / 2.0f, o.height / 2.0f);
        ctx.scale(s, s);
        ctx.drawImage(probe, -(total / 2.0f + 60.0f), -268.0f);
        ctx.restore();
    }, true, true, "decal:" + text.substr(0, 16));
    if (o.bleed) bleedTexture(asset, o.fill);
    return asset;
}

/** Build an emblem texture: orbit sigil + wordmark. */
struct WordmarkOpts {
    int width = 1024;
    int height = 384;
    std::string mark = "#e9e7e0";
    std::string accent = "#e2672e";
    std::string text = "LONG ASCENT";
};

TextureAsset* wordmarkTexture(const WordmarkOpts& o = WordmarkOpts{}) {
    const int width = o.width, height = o.height;
    const std::string font = "900 260px \"Helvetica Neue\", Helvetica, Arial, sans-serif";
    Canvas2D pctx(8, 8);
    pctx.setFont(font);
    pctx.setLetterSpacing(2.0f);
    const float tw = pctx.measureTextWidth(o.text);
    const float markSize = float(height) * 0.64f;
    const float gap = float(height) * 0.12f;
    const float total = markSize + gap + tw;
    const float scale = std::min((float(width) * 0.9f) / total, (float(height) * 0.72f) / markSize);
    const float ox = (float(width) - total * scale) / 2.0f;

    TextureAsset* asset = canvasTexture(width, height, [&](Canvas2D& ctx) {
        ctx.save();
        ctx.translate(ox, float(height) / 2.0f);
        ctx.scale(scale, scale);
        // sigil
        const float cx = markSize / 2.0f, cy = 0.0f, r = markSize * 0.38f;
        ctx.setStrokeStyle(o.mark);
        ctx.setLineWidth(markSize * 0.055f);
        ctx.beginPath();
        ctx.ellipse(cx, cy, r, r * 0.38f, -0.55f, 0.0f, TAU);
        ctx.stroke();
        ctx.beginPath();
        ctx.ellipse(cx, cy, r * 0.88f, r * 0.32f, 0.95f, 0.0f, TAU);
        ctx.setStrokeStyle(o.accent);
        ctx.setLineWidth(markSize * 0.035f);
        ctx.stroke();
        ctx.setFillStyle(o.mark);
        ctx.beginPath();
        ctx.arc(cx, cy, markSize * 0.085f, 0.0f, TAU);
        ctx.fill();
        ctx.setFillStyle(o.accent);
        ctx.beginPath();
        ctx.arc(cx + r * 0.88f, cy - r * 0.5f, markSize * 0.045f, 0.0f, TAU);
        ctx.fill();
        // wordmark
        ctx.setFillStyle(o.mark);
        ctx.setFont(font);
        ctx.setLetterSpacing(2.0f);
        ctx.setTextBaseline("middle");
        ctx.setTextAlign("left");
        ctx.fillText(o.text, markSize + gap, markSize * 0.04f);
        ctx.restore();
    }, true, true, "wordmark");
    bleedTexture(asset, o.mark);
    return asset;
}

// ---------------------------------------------------------------------------
// Alpha-tested grass / bush card assets
// ---------------------------------------------------------------------------

TextureAsset* grassCardTexture(const std::string& kind = "green") {
    const bool dry = kind == "dry";
    Rng rng(dry ? 0x51a7u : 0x51a8u);
    const char* basePal[3];
    const char* midPal[3];
    const char* tipPal[3];
    const char* seedPal[3];
    if (dry) {
        basePal[0] = "#38301e"; basePal[1] = "#473b24"; basePal[2] = "#57472c";
        midPal[0] = "#6c5b35"; midPal[1] = "#7e693d"; midPal[2] = "#8c7242";
        tipPal[0] = "#ad9562"; tipPal[1] = "#bea571"; tipPal[2] = "#c9ae7b";
        seedPal[0] = "#c3a96e"; seedPal[1] = "#b39559"; seedPal[2] = "#d0b37f";
    } else {
        basePal[0] = "#243219"; basePal[1] = "#2e3d1e"; basePal[2] = "#394826";
        midPal[0] = "#4c5c2c"; midPal[1] = "#586934"; midPal[2] = "#637238";
        tipPal[0] = "#8b9752"; tipPal[1] = "#9da35f"; tipPal[2] = "#afb070";
        seedPal[0] = "#a99a63"; seedPal[1] = "#b8a46d"; seedPal[2] = "#9f905c";
    }
    return canvasTexture(256, 256, [&](Canvas2D& ctx) {
        const float w = 256.0f, h = 256.0f;
        ctx.clearRect(0, 0, w, h);
        ctx.setLineCap("round");
        ctx.setLineJoin("round");
        const int count = dry ? 34 : 42;
        for (int i = 0; i < count; i++) {
            // Triangular cluster around the centre; roots are dense at the bottom.
            const float r1 = rng(), r2 = rng(), r3 = rng();
            const float bx = w * 0.5f + (r1 + r2 + r3 - 1.5f) * w * 0.32f;
            const float by = h - 2.0f;
            const float height = h * (0.26f + std::pow(rng(), 0.78f) * 0.70f);
            const float lean = (rng() - 0.5f) * w * 0.5f;
            const float tipX = clampf(bx + lean, 4.0f, w - 4.0f);
            const float tipY = by - height;
            const float bendX = bx + lean * 0.26f + (rng() - 0.5f) * w * 0.06f;
            const float bendY = by - height * 0.56f;
            const float width = (dry ? 1.0f : 1.25f) + rng() * 2.0f;
            const float pb = rng(), pm = rng(), pt = rng();
            const char* baseCol = basePal[int(pb * 3.0f) % 3];
            const char* midCol = midPal[int(pm * 3.0f) % 3];
            const char* tipCol = tipPal[int(pt * 3.0f) % 3];
            CanvasGradient grad = ctx.createLinearGradient(bx, by, tipX, tipY);
            grad.addColorStop(0.0f, baseCol);
            grad.addColorStop(0.52f, midCol);
            grad.addColorStop(1.0f, tipCol);
            ctx.setStrokeStyle(grad);
            ctx.setLineWidth(width);
            ctx.beginPath();
            ctx.moveTo(bx, by);
            ctx.quadraticCurveTo(bendX, bendY, tipX, tipY);
            ctx.stroke();

            // Pale seed heads on the taller stems.
            if (rng() < (dry ? 0.32f : 0.10f) && height > h * 0.5f) {
                const float angle = std::atan2(tipY - bendY, tipX - bendX) + PI * 0.5f;
                ctx.save();
                ctx.translate(tipX, tipY);
                ctx.rotate(angle);
                ctx.setFillStyle(seedPal[int(rng() * 3.0f) % 3]);
                for (int k = 0; k < 3; k++) {
                    ctx.beginPath();
                    ctx.ellipse(float(k) * 2.6f, 3.2f, 1.25f, 3.2f, 0.0f, 0.0f, TAU);
                    ctx.fill();
                }
                ctx.restore();
            }
        }
    }, true, true, "grass-card-" + kind);
}

TextureAsset* bushCardTexture(const std::string& kind = "green") {
    const bool dry = kind == "dry";
    Rng rng(dry ? 0x7b22u : 0x7b23u);
    const char* greens[5];
    if (dry) {
        greens[0] = "#342c1c"; greens[1] = "#443722"; greens[2] = "#51422a"; greens[3] = "#5e4d31"; greens[4] = "#6c5937";
    } else {
        greens[0] = "#1d2814"; greens[1] = "#27351a"; greens[2] = "#334221"; greens[3] = "#405027"; greens[4] = "#50602f";
    }
    const char* seedCol = dry ? "#8f7a4d" : "#7d7547";
    return canvasTexture(256, 256, [&](Canvas2D& ctx) {
        const float w = 256.0f, h = 256.0f;
        ctx.clearRect(0, 0, w, h);
        ctx.setLineCap("round");
        const float cx = w * 0.5f, cy = h * 0.58f;
        const char* browns[3] = {"rgba(45,35,23,0.85)", "rgba(58,45,29,0.8)", "rgba(38,31,21,0.9)"};
        // Branch structure.
        for (int i = 0; i < 11; i++) {
            const float bx = cx + (rng() - 0.5f) * w * 0.18f;
            const float tx = cx + (rng() - 0.5f) * w * 0.72f;
            const float ty = h * (0.22f + rng() * 0.44f);
            const float mx = cx + (rng() - 0.5f) * w * 0.38f;
            ctx.setStrokeStyle(browns[i % 3]);
            ctx.setLineWidth(1.2f + rng() * 2.2f);
            ctx.beginPath();
            ctx.moveTo(bx, h - 2.0f);
            ctx.quadraticCurveTo(mx, h * 0.64f, tx, ty);
            ctx.stroke();
        }
        // Dense, irregular leaf clusters.
        for (int i = 0; i < 320; i++) {
            const float ang = rng() * TAU;
            const float rad = std::pow(rng(), 0.62f);
            const float px = cx + std::cos(ang) * rad * w * 0.43f;
            const float py = cy + std::sin(ang) * rad * h * 0.37f;
            const float size = 1.4f + rng() * 3.9f;
            const int shade = int(rng() * 5.0f) % 5;
            ctx.setFillStyle(greens[shade]);
            ctx.setGlobalAlpha(0.82f + rng() * 0.18f);
            const float rx = size * (0.55f + rng() * 0.4f);
            const float ry = size * (0.9f + rng() * 0.6f);
            const float rot = rng() * TAU;
            ctx.beginPath();
            ctx.ellipse(px, py, rx, ry, rot, 0.0f, TAU);
            ctx.fill();
        }
        // A few pale seed heads / dried twigs above the canopy.
        for (int i = 0; i < 16; i++) {
            ctx.setGlobalAlpha(0.85f);
            ctx.setStrokeStyle(seedCol);
            ctx.setLineWidth(1.1f);
            const float sx = cx + (rng() - 0.5f) * w * 0.72f;
            const float sy = h * (0.2f + rng() * 0.36f);
            ctx.beginPath();
            ctx.moveTo(sx, sy + 10.0f + rng() * 18.0f);
            ctx.lineTo(sx + (rng() - 0.5f) * 14.0f, sy);
            ctx.stroke();
        }
        ctx.setGlobalAlpha(1.0f);
    }, true, true, "bush-card-" + kind);
}

TextureAsset* groundDetailTexture() {
    Rng rng(0x5eedu);
    const int size = 512;
    return canvasTexture(size, size, [&](Canvas2D& ctx) {
        const float w = 512.0f, h = 512.0f;
        ctx.setFillStyle("#5b6435");
        ctx.fillRect(0, 0, w, h);
        // Broad tonal patches, wrapped around the edges for seamless tiling.
        const char* tones[6] = {"#525d2d", "#646f38", "#4b5628", "#767142", "#6d633d", "#5a6132"};
        for (int i = 0; i < 170; i++) {
            const float x = rng() * w, y = rng() * h;
            const float rx = 18.0f + rng() * 58.0f, ry = 12.0f + rng() * 38.0f;
            const float rot = rng() * TAU;
            const char* col = tones[int(rng() * 6.0f) % 6];
            ctx.setGlobalAlpha(0.06f + rng() * 0.09f);
            ctx.setFillStyle(col);
            for (float ox : {-w, 0.0f, w}) {
                for (float oy : {-h, 0.0f, h}) {
                    if (x + ox + rx < 0 || x + ox - rx > w || y + oy + ry < 0 || y + oy - ry > h) continue;
                    ctx.beginPath();
                    ctx.ellipse(x + ox, y + oy, rx, ry, rot, 0.0f, TAU);
                    ctx.fill();
                }
            }
        }
        // Closely packed blade strokes.
        const char* blades[8] = {"#33411f", "#3c4a23", "#465329", "#525f2e", "#626c37", "#747c3d", "#878348", "#7f7447"};
        ctx.setLineCap("round");
        for (int i = 0; i < 5600; i++) {
            const float x = rng() * w, y = rng() * h;
            const float len = 3.0f + std::pow(rng(), 0.8f) * 13.0f;
            const float lean = (rng() - 0.5f) * 11.0f;
            const char* col = blades[int(rng() * 8.0f) % 8];
            ctx.setStrokeStyle(col);
            ctx.setLineWidth(0.7f + rng() * 1.55f);
            ctx.setGlobalAlpha(0.34f + rng() * 0.55f);
            const bool lowX = x < 16.0f, highX = x > w - 16.0f;
            const bool lowY = y < 16.0f, highY = y > h - 16.0f;
            const float xs[2] = {0.0f, lowX ? w : -w};
            const float ys[2] = {0.0f, lowY ? h : -h};
            const int nx = (lowX || highX) ? 2 : 1;
            const int ny = (lowY || highY) ? 2 : 1;
            for (int ix = 0; ix < nx; ix++) {
                for (int iy = 0; iy < ny; iy++) {
                    const float ox = xs[ix], oy = ys[iy];
                    ctx.beginPath();
                    ctx.moveTo(x + ox, y + oy);
                    ctx.quadraticCurveTo(x + ox + lean * 0.25f, y + oy - len * 0.55f, x + ox + lean, y + oy - len);
                    ctx.stroke();
                }
            }
        }
        ctx.setGlobalAlpha(1.0f);
        // Occasional pale seed flecks.
        for (int i = 0; i < 420; i++) {
            ctx.setGlobalAlpha(0.18f + rng() * 0.22f);
            const bool light = rng() < 0.5f;
            ctx.setFillStyle(light ? "#c0ad78" : "#a59a6a");
            const float x = rng() * w, y = rng() * h;
            const float rad = 0.5f + rng() * 1.1f;
            ctx.beginPath();
            ctx.arc(x, y, rad, 0.0f, TAU);
            ctx.fill();
        }
        ctx.setGlobalAlpha(1.0f);
    }, true, true, "ground-detail-turf");
}

// ---------------------------------------------------------------------------
// Materials
// ---------------------------------------------------------------------------

struct Materials {
    // launchPalette()
    Material* paintWhite = nullptr;
    Material* paintCream = nullptr;
    Material* paintOrange = nullptr;
    Material* paintNavy = nullptr;
    Material* composite = nullptr;
    Material* darkSteel = nullptr;
    Material* rawSteel = nullptr;
    Material* nozzle = nullptr;
    Material* towerRed = nullptr;
    Material* towerSteel = nullptr;
    Material* towerDark = nullptr;
    Material* concreteWhite = nullptr;
    Material* concrete = nullptr;
    Material* asphalt = nullptr;
    Material* hazardYellow = nullptr;
    Material* hazardBlack = nullptr;
    Material* tankWhite = nullptr;
    Material* tankBlue = nullptr;
    Material* pipeInsulation = nullptr;
    Material* grass = nullptr;
    Material* water = nullptr;
    // extras
    Material* engineDark = nullptr;
    Material* engineBay = nullptr;
    Material* flameHot = nullptr;
    Material* flameOuter = nullptr;
    Material* concretePad = nullptr;
    Material* padWalls = nullptr;
    Material* apron = nullptr;
    Material* road = nullptr;
    Material* lampWarm = nullptr;
    Material* lampWhite = nullptr;
    Material* lampRed = nullptr;
    Material* hazard = nullptr;
    Material* tankWhite2 = nullptr;
    Material* tankBlue2 = nullptr;
    Material* tankOrange = nullptr;
    Material* buildingWhite = nullptr;
    Material* buildingGray = nullptr;
    Material* roofGray = nullptr;
    Material* glassDark = nullptr;
    Material* tire = nullptr;
    Material* truckWhite = nullptr;
    Material* truckOrange = nullptr;
    Material* truckSteel = nullptr;
    Material* darkTrim = nullptr;
    Material* fence = nullptr;
    Material* scrubDark = nullptr;
    Material* scrubOlive = nullptr;
    Material* scrubDry = nullptr;
    Material* rockMat = nullptr;
    Material* coreOrange = nullptr;
    Material* coreSeam = nullptr;
    Material* gantryGray = nullptr;
    Material* grassCardGreen = nullptr;
    Material* grassCardDry = nullptr;
    Material* bushCardGreen = nullptr;
    Material* bushCardDry = nullptr;
};

Materials buildMaterials() {
    Materials m;
    const LaunchPalette p = launchPalette();
    m.paintWhite = p.paintWhite;
    m.paintCream = p.paintCream;
    m.paintOrange = p.paintOrange;
    m.paintNavy = p.paintNavy;
    m.composite = p.composite;
    m.darkSteel = p.darkSteel;
    m.rawSteel = p.rawSteel;
    m.towerRed = p.towerRed;
    m.towerSteel = p.towerSteel;
    m.towerDark = p.towerDark;
    m.concreteWhite = p.concreteWhite;
    m.concrete = p.concrete;
    m.asphalt = p.asphalt;
    m.hazardYellow = p.hazardYellow;
    m.hazardBlack = p.hazardBlack;
    m.tankWhite = p.tankWhite;
    m.tankBlue = p.tankBlue;
    m.pipeInsulation = p.pipeInsulation;
    m.grass = p.grass;
    m.water = p.water;

    m.engineDark = material("engine-dark")
        .color("#25282b").roughness(0.5f).metallic(0.82f).detail(0.35f, 4.0f).build();
    m.flameHot = material("flame-hot")
        .shader("flame").color("#ffd38d").emissive("#ffc27a").emissiveIntensity(26.0f)
        .transparent(true).opacity(0.96f).shadows(false, false).side("double").build();
    m.flameOuter = material("flame-outer")
        .shader("flame").color("#ff8a36").emissive("#ff6a20").emissiveIntensity(8.5f)
        .transparent(true).opacity(0.38f).shadows(false, false).side("double").build();
    m.concretePad = material("pad-concrete")
        .color("#7f7b72").roughness(0.9f).metallic(0.0f).shader("pad").params(6.0f, 1.0f, 0.0f, 0.0f).build();
    m.padWalls = material("pad-walls")
        .color("#78746c").roughness(0.92f).metallic(0.0f).shader("pad").params(6.0f, 0.0f, 0.0f, 0.0f).build();
    m.apron = material("apron-concrete")
        .color("#56534c").roughness(0.94f).metallic(0.0f).shader("pad").params(5.0f, 0.0f, 0.0f, 0.0f).build();
    m.road = material("asphalt")
        .color("#242527").roughness(0.84f).metallic(0.0f).shader("pad").params(8.0f, 0.0f, 0.0f, 0.0f).build();
    m.lampWarm = lampMaterial("lamp-warm", "#ffc27a", 26.0f, "#1a120a");
    m.lampWhite = lampMaterial("lamp-white", "#e8f2ff", 18.0f, "#111418");
    m.lampRed = lampMaterial("lamp-red", "#ff3518", 14.0f, "#200604");
    m.hazard = m.hazardYellow;
    m.tankWhite2 = material("tank-white-2")
        .color("#c9c7bf").roughness(0.42f).metallic(0.06f).clearcoat(0.3f).detail(0.25f, 1.7f).build();
    m.tankBlue2 = material("tank-blue-2")
        .color("#275a7a").roughness(0.42f).metallic(0.1f).clearcoat(0.3f).detail(0.25f, 1.8f).build();
    m.tankOrange = material("tank-orange")
        .color("#d95e24").roughness(0.42f).metallic(0.08f).clearcoat(0.3f).detail(0.25f, 1.8f).build();
    m.buildingWhite = material("building-white")
        .color("#c8c5bc").roughness(0.74f).metallic(0.02f).detail(0.22f, 0.7f).build();
    m.buildingGray = material("building-gray")
        .color("#858a8d").roughness(0.7f).metallic(0.15f).detail(0.2f, 0.9f).build();
    m.roofGray = material("roof-gray")
        .color("#5c6469").roughness(0.6f).metallic(0.35f).detail(0.3f, 0.8f).build();
    m.glassDark = material("glass-dark")
        .color("#0f1a22").roughness(0.08f).metallic(0.65f).clearcoat(0.5f).clearcoatRoughness(0.05f).build();
    m.tire = material("tire").color("#0d0d0e").roughness(0.86f).metallic(0.0f).build();
    m.truckWhite = material("truck-white").color("#dbd9d0").roughness(0.45f).metallic(0.1f).clearcoat(0.25f).build();
    m.truckOrange = material("truck-orange").color("#d75a22").roughness(0.45f).metallic(0.1f).clearcoat(0.25f).build();
    m.truckSteel = material("truck-steel").color("#7b7d7c").roughness(0.5f).metallic(0.65f).build();
    m.darkTrim = material("dark-trim").color("#1b1d1f").roughness(0.6f).metallic(0.25f).build();
    m.fence = material("fence-steel").color("#6f7577").roughness(0.55f).metallic(0.7f).build();
    m.scrubDark = material("scrub-dark").color("#1f2614").roughness(0.96f).metallic(0.0f).build();
    m.scrubOlive = material("scrub-olive").color("#34361d").roughness(0.96f).metallic(0.0f).build();
    m.scrubDry = material("scrub-dry").color("#4a3f28").roughness(0.97f).metallic(0.0f).build();
    m.rockMat = material("coastal-rock").color("#3e3a34").roughness(0.94f).metallic(0.0f).build();
    m.coreOrange = material("core-foam-orange")
        .color("#c9581f").roughness(0.5f).metallic(0.02f).clearcoat(0.16f).clearcoatRoughness(0.35f)
        .detail(0.5f, 1.35f).build();
    m.coreSeam = material("core-foam-seam")
        .color("#a44315").roughness(0.56f).metallic(0.02f).clearcoat(0.1f).detail(0.35f, 2.4f).build();
    m.gantryGray = material("gantry-gray")
        .color("#8b9091").roughness(0.53f).metallic(0.33f).detail(0.42f, 2.6f).build();
    m.grassCardGreen = material("grass-card-green")
        .color("#ffffff").roughness(0.88f).metallic(0.0f).shader("foliage").side("double")
        .alphaTest(0.34f).lodBias(0.9f).detail(0.18f, 4.0f).baseColor(grassCardTexture("green")).build();
    m.grassCardDry = material("grass-card-dry")
        .color("#ffffff").roughness(0.9f).metallic(0.0f).shader("foliage").side("double")
        .alphaTest(0.34f).lodBias(0.9f).detail(0.18f, 4.0f).baseColor(grassCardTexture("dry")).build();
    m.bushCardGreen = material("bush-card-green")
        .color("#ffffff").roughness(0.92f).metallic(0.0f).shader("foliage").side("double")
        .alphaTest(0.32f).lodBias(0.8f).detail(0.2f, 3.0f).baseColor(bushCardTexture("green")).build();
    m.bushCardDry = material("bush-card-dry")
        .color("#ffffff").roughness(0.93f).metallic(0.0f).shader("foliage").side("double")
        .alphaTest(0.32f).lodBias(0.8f).detail(0.2f, 3.0f).baseColor(bushCardTexture("dry")).build();

    // Extra materials that only exist on the rocket/pad share names with the palette.
    m.engineBay = m.engineDark;
    m.nozzle = material("niobium-nozzle")
        .color("#4a403c").roughness(0.38f).metallic(0.92f).side("double").detail(0.45f, 8.0f).build();
    return m;
}

// ---------------------------------------------------------------------------
// Long Ascent 07 — heavy-lift launch vehicle
// ---------------------------------------------------------------------------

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

RocketHandles buildRocket(Scene* scene, Materials& m) {
    Node* root = new Node("rocket");
    root->position = {0.0f, ROCKET_BASE, 0.0f};
    scene->add(root);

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

// ---------------------------------------------------------------------------
// Pad deck, apron, roads and the steel launch table
// ---------------------------------------------------------------------------

float buildPadSurface(Scene* scene, Materials& m) {
    const float R_OUT = 36.0f, R_IN = 7.2f;
    const int N = 128;
    Geometry top, walls;
    const auto addQuad = [](Geometry& g, const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
                            const Vec3& na, const Vec3& nb, const Vec3& nc, const Vec3& nd,
                            const Vec2& uva, const Vec2& uvb, const Vec2& uvc, const Vec2& uvd,
                            const Vec4& ta, const Vec4& tb, const Vec4& tc, const Vec4& td) {
        const uint32_t base = uint32_t(g.positions.size() / 3);
        const Vec3 P[4] = {a, b, c, d};
        const Vec3 Nn[4] = {na, nb, nc, nd};
        const Vec2 U[4] = {uva, uvb, uvc, uvd};
        const Vec4 Tn[4] = {ta, tb, tc, td};
        for (int i = 0; i < 4; i++) {
            g.positions.insert(g.positions.end(), {P[i].x, P[i].y, P[i].z});
            g.normals.insert(g.normals.end(), {Nn[i].x, Nn[i].y, Nn[i].z});
            g.uvs.insert(g.uvs.end(), {U[i].x, U[i].y});
            g.tangents.insert(g.tangents.end(), {Tn[i].x, Tn[i].y, Tn[i].z, Tn[i].w});
        }
        g.indices.insert(g.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    };
    for (int i = 0; i < N; i++) {
        const float t0 = (float(i) / float(N)) * TAU, t1 = (float(i + 1) / float(N)) * TAU;
        const float c0 = std::cos(t0), s0 = std::sin(t0), c1 = std::cos(t1), s1 = std::sin(t1);
        const float R0 = octagonRadius(t0, R_OUT), R1 = octagonRadius(t1, R_OUT);
        const Vec3 in0{c0 * R_IN, PAD_TOP, s0 * R_IN}, in1{c1 * R_IN, PAD_TOP, s1 * R_IN};
        const Vec3 ou0{c0 * R0, PAD_TOP, s0 * R0}, ou1{c1 * R1, PAD_TOP, s1 * R1};
        // Top ring (v = radial fraction, used for painted deck markings).
        {
            const uint32_t base = uint32_t(top.positions.size() / 3);
            const Vec3 P[4] = {in0, in1, ou1, ou0};
            const float U0 = float(i) / float(N), U1 = float(i + 1) / float(N);
            const Vec2 UV[4] = {{U0, 0.0f}, {U1, 0.0f}, {U1, 1.0f}, {U0, 1.0f}};
            for (int k = 0; k < 4; k++) {
                top.positions.insert(top.positions.end(), {P[k].x, P[k].y, P[k].z});
                top.normals.insert(top.normals.end(), {0, 1, 0});
                top.uvs.insert(top.uvs.end(), {UV[k].x, UV[k].y});
                top.tangents.insert(top.tangents.end(), {1, 0, 0, 1});
            }
            top.indices.insert(top.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        }
        // Outer wall.
        const Vec3 ob0{c0 * R0, 0.08f, s0 * R0}, ob1{c1 * R1, 0.08f, s1 * R1};
        const Vec3 no0{c0, 0.0f, s0}, no1{c1, 0.0f, s1};
        const Vec4 tw{0.0f, 0.15f, 0.99f, 1.0f};
        addQuad(walls, ou0, ou1, ob1, ob0, no0, no1, no1, no0,
                {float(i) / float(N), 1.0f}, {float(i + 1) / float(N), 1.0f},
                {float(i + 1) / float(N), 0.0f}, {float(i) / float(N), 0.0f},
                tw, tw, tw, tw);
        // Inner wall facing the flame pit.
        const Vec3 in0b{c0 * R_IN, 0.2f, s0 * R_IN}, in1b{c1 * R_IN, 0.2f, s1 * R_IN};
        const Vec3 ni0{-c0, 0.0f, -s0}, ni1{-c1, 0.0f, -s1};
        const Vec4 ti{0.0f, 0.0f, 1.0f, 1.0f};
        addQuad(walls, in0b, in1b, in1, in0, ni0, ni1, ni1, ni0,
                {float(i) / float(N), 0.6f}, {float(i + 1) / float(N), 0.6f},
                {float(i + 1) / float(N), 0.0f}, {float(i) / float(N), 0.0f},
                ti, ti, ti, ti);
    }
    Mesh* topMesh = new Mesh(new Geometry(finalizePlain(std::move(top))), m.concretePad, "pad-deck", true, true, false, false);
    scene->add(topMesh);
    Mesh* wallMesh = new Mesh(new Geometry(finalizePlain(std::move(walls))), m.padWalls, "pad-walls", true, true, false, false);
    scene->add(wallMesh);

    // Apron disc under the pad.
    Mesh* apron = new Mesh(new Geometry(finalizePlain(discGeometry(52.0f, 128))), m.apron, "apron", false, true, false, false);
    apron->position = {0.0f, 0.012f, 0.0f};
    scene->add(apron);

    // Service road with dashed centre line.
    Mesh* road = new Mesh(new Geometry(finalizePlain(roadGeometry(43.0f, 300.0f, 8.2f, 3.0f))), m.road, "service-road", false, true, false, false);
    road->position = {0.0f, 0.03f, 0.0f};
    scene->add(road);

    PartMap pm;
    for (float z = 50.0f; z < 295.0f; z += 8.5f) {
        const float x = roadCenterX(z), x2 = roadCenterX(z + 2.6f);
        const float mx = (x + x2) / 2.0f, mz = z + 1.3f;
        const Vec3 dir = v3Normalize({x2 - x, 0.0f, 2.6f});
        const float yaw = std::atan2(dir.x, dir.z);
        pm.get(m.hazardYellow).addBox(0.16f, 0.01f, 2.4f, m4Mul(m4Translation(mx, 0.047f, mz), m4RotationY(yaw)));
    }
    pm.finish(scene, {0.0f, 0.0f, 0.0f}, "road-");

    // Pad access stairs on the south flat.
    PartMap stairPm;
    const float stairW = 10.4f, run = 0.5f, rise = 0.2f;
    const int steps = 15;
    for (int i = 0; i < steps; i++) {
        const float z = 33.35f + float(steps - 1 - i) * run + run / 2.0f;
        const float topY = float(i + 1) * rise;
        stairPm.get(m.apron).addBox(stairW, topY, run, m4Translation(0.0f, topY / 2.0f, z));
    }
    stairPm.finish(scene, {0.0f, 0.0f, 0.0f}, "stairs-");

    // Stair handrails.
    PartMap railPm;
    for (float side : {-1.0f, 1.0f}) {
        const float x = side * (stairW / 2.0f + 0.12f);
        for (int i = 0; i <= steps; i += 2) {
            const float z = 33.35f + float(steps - 1 - i) * run + run / 2.0f;
            const float topY = float(i + 1) * rise;
            railPm.get(m.towerSteel).addBox(0.09f, 1.05f, 0.09f, m4Translation(x, topY + 0.52f, z));
        }
        const Vec3 a{x, 3.0f + 1.02f, 33.2f};
        const Vec3 b{x, 0.2f + 1.02f, 41.35f};
        railPm.get(m.hazardYellow).addBeam(a, b, 0.085f, 0.085f);
        railPm.get(m.towerSteel).addBeam({x, a.y - 0.45f, a.z}, {x, b.y - 0.45f, b.z}, 0.055f, 0.055f);
    }
    railPm.finish(scene, {0.0f, 0.0f, 0.0f}, "stair-rails-");
    return R_OUT;
}

void addDeckRailings(Scene* scene, Materials& m, float R_OUT) {
    PartMap pm;
    const float Rc = R_OUT - 0.55f;
    for (int k = 0; k < 8; k++) {
        const float normal = float(k) * PI / 4.0f;
        const float a = normal - PI / 8.0f + 0.006f;
        const float b = normal + PI / 8.0f - 0.006f;
        const Vec3 A{std::cos(a) * Rc, PAD_TOP, std::sin(a) * Rc};
        const Vec3 B{std::cos(b) * Rc, PAD_TOP, std::sin(b) * Rc};
        // Leave a wide opening for the stairs on the south face.
        std::vector<std::pair<Vec3, Vec3>> segments;
        if (k == 2) {
            const auto mix = [&](float t) {
                return Vec3{lerpf(A.x, B.x, t), PAD_TOP, lerpf(A.z, B.z, t)};
            };
            segments.push_back({A, mix(0.28f)});
            segments.push_back({mix(0.72f), B});
        } else {
            segments.push_back({A, B});
        }
        for (const auto& seg : segments) {
            const Vec3& aP = seg.first;
            const Vec3& bP = seg.second;
            const float len = v3Dist(aP, bP);
            const int nPosts = std::max(2, int(std::round(len / 2.6f)));
            for (int i = 0; i <= nPosts; i++) {
                const float t = float(i) / float(nPosts);
                const float px = lerpf(aP.x, bP.x, t), pz = lerpf(aP.z, bP.z, t);
                pm.get(m.towerSteel).addBox(0.085f, 1.1f, 0.085f, m4Translation(px, PAD_TOP + 0.55f, pz));
            }
            for (float h : {0.56f, 1.06f}) {
                const float w = h > 0.8f ? 0.09f : 0.055f;
                pm.get(h > 0.8f ? m.hazardYellow : m.towerSteel).addBeam(
                    {aP.x, PAD_TOP + h, aP.z}, {bP.x, PAD_TOP + h, bP.z}, w, w);
            }
        }
    }
    pm.finish(scene, {0.0f, 0.0f, 0.0f}, "deck-rail-");
}

void buildLaunchTable(Scene* scene, Materials& m) {
    PartMap pm;
    const float topY = TABLE_TOP;
    const float half = 9.5f, hole = 3.6f, thick = 1.15f;
    // Four heavy ring slabs around the engine opening.
    const float sideW = (half * 2.0f - hole * 2.0f) / 2.0f;
    pm.get(m.towerDark).addBox(half * 2.0f, thick, sideW, m4Translation(0.0f, topY - thick / 2.0f, hole + sideW / 2.0f));
    pm.get(m.towerDark).addBox(half * 2.0f, thick, sideW, m4Translation(0.0f, topY - thick / 2.0f, -(hole + sideW / 2.0f)));
    pm.get(m.towerDark).addBox(sideW, thick, hole * 2.0f, m4Translation(hole + sideW / 2.0f, topY - thick / 2.0f, 0.0f));
    pm.get(m.towerDark).addBox(sideW, thick, hole * 2.0f, m4Translation(-(hole + sideW / 2.0f), topY - thick / 2.0f, 0.0f));
    // Machined edge trims.
    for (float z : {hole + 0.05f, half - 0.05f}) {
        pm.get(m.rawSteel).addBox(half * 2.0f, 0.12f, 0.16f, m4Translation(0.0f, topY + 0.02f, z));
        pm.get(m.rawSteel).addBox(half * 2.0f, 0.12f, 0.16f, m4Translation(0.0f, topY + 0.02f, -z));
    }
    for (float x : {hole + 0.05f, half - 0.05f}) {
        pm.get(m.rawSteel).addBox(0.16f, 0.12f, hole * 2.0f, m4Translation(x, topY + 0.02f, 0.0f));
        pm.get(m.rawSteel).addBox(0.16f, 0.12f, hole * 2.0f, m4Translation(-x, topY + 0.02f, 0.0f));
    }

    // Four lattice legs and cross bracing.
    const float legX = 8.25f;
    for (float sx : {-1.0f, 1.0f}) {
        for (float sz : {-1.0f, 1.0f}) {
            const float lx = sx * legX, lz = sz * legX;
            pm.get(m.towerSteel).addBox(1.0f, topY - PAD_TOP - thick, 1.0f,
                                        m4Translation(lx, (topY - thick + PAD_TOP) / 2.0f, lz));
            pm.get(m.towerDark).addBox(1.18f, 0.45f, 1.18f, m4Translation(lx, PAD_TOP + 0.24f, lz));
            pm.get(m.towerDark).addBox(1.18f, 0.45f, 1.18f, m4Translation(lx, topY - thick - 0.3f, lz));
        }
    }
    // Side X-bracing.
    for (float z : {-legX, legX}) {
        pm.get(m.towerSteel).addBeam({-legX, PAD_TOP + 0.5f, z}, {legX, topY - thick - 0.3f, z}, 0.28f, 0.28f);
        pm.get(m.towerSteel).addBeam({legX, PAD_TOP + 0.5f, z}, {-legX, topY - thick - 0.3f, z}, 0.28f, 0.28f);
    }
    for (float x : {-legX, legX}) {
        pm.get(m.towerSteel).addBeam({x, PAD_TOP + 0.5f, -legX}, {x, topY - thick - 0.3f, legX}, 0.28f, 0.28f);
        pm.get(m.towerSteel).addBeam({x, PAD_TOP + 0.5f, legX}, {x, topY - thick - 3.0f, -legX}, 0.24f, 0.24f);
    }
    // Mid-height ring beam.
    for (float s : {-1.0f, 1.0f}) {
        pm.get(m.towerDark).addBeam({-legX, 8.8f, s * legX}, {legX, 8.8f, s * legX}, 0.3f, 0.3f);
        pm.get(m.towerDark).addBeam({s * legX, 8.8f, -legX}, {s * legX, 8.8f, legX}, 0.3f, 0.3f);
    }

    // Hold-down arms on the boosters.
    for (float side : {-1.0f, 1.0f}) {
        for (float zs : {-1.0f, 1.0f}) {
            const float bx = side * 4.82f;
            const Vec3 base{bx, topY, zs * 3.95f};
            const Vec3 foot{bx, topY + 2.5f, zs * 2.25f};
            pm.get(m.hazardYellow).addBeam(base, foot, 0.4f, 0.62f);
            pm.get(m.towerDark).addBox(0.85f, 0.5f, 0.85f, m4Translation(base.x, topY + 0.25f, base.z));
            pm.get(m.rawSteel).addStrut({bx, topY + 0.15f, zs * 4.4f}, {bx, topY + 1.7f, zs * 2.95f}, 0.13f, 10);
            pm.get(m.hazardYellow).addBox(0.56f, 0.34f, 0.5f, m4Translation(foot.x, foot.y + 0.08f, foot.z - zs * 0.1f));
        }
    }
    // Hold-down lugs for the core are tucked behind the flame hole rim.
    for (float sx : {-1.0f, 1.0f}) {
        for (float sz : {-1.0f, 1.0f}) {
            pm.get(m.hazardYellow).addBeam({sx * 4.3f, topY + 0.15f, sz * 4.3f},
                                           {sx * 1.85f, topY + 0.95f, sz * 1.85f}, 0.34f, 0.46f);
        }
    }

    // Rainbird / deluge risers around the table.
    for (const Vec2& pr : {Vec2{9.2f, 2.2f}, Vec2{-9.2f, -2.2f}, Vec2{2.4f, 9.2f}, Vec2{-2.4f, -9.2f}}) {
        pm.get(m.rawSteel).addCylinder(0.2f, 0.15f, 4.6f, 16, m4Translation(pr.x, topY + 2.3f, pr.y));
        pm.get(m.rawSteel).addCylinder(0.34f, 0.26f, 0.6f, 16, m4Translation(pr.x, topY + 4.8f, pr.y));
        pm.get(m.darkTrim).addCylinder(0.42f, 0.42f, 0.26f, 16, m4Translation(pr.x, topY + 5.2f, pr.y));
    }

    // Pipes along the table's south edge.
    const std::vector<Vec3> pipePts = {
        {-9.3f, topY - 0.9f, 9.0f}, {-4.5f, topY - 1.1f, 9.25f}, {4.5f, topY - 1.1f, 9.25f}, {9.3f, topY - 0.9f, 9.0f},
    };
    pm.get(m.pipeInsulation).add(tubeGeometry(pipePts, 0.24f, 14));
    pm.get(m.darkTrim).add(tubeGeometry(
        {{9.35f, topY - 0.9f, 8.95f}, {9.35f, topY - 7.0f, 8.95f}, {9.35f, topY - 10.6f, 8.3f}}, 0.22f, 14));

    // Flame pit: floor, deflector and scorched shadow around the table.
    pm.get(m.darkTrim).addCylinder(7.15f, 7.15f, 0.3f, 72, m4Translation(0.0f, 0.25f, 0.0f));
    pm.get(m.towerDark).addBox(11.0f, 0.8f, 3.6f, m4Mul(m4Translation(-3.0f, 5.3f, 0.0f), m4RotationZ(0.55f)));
    pm.get(m.towerDark).addBox(11.0f, 0.8f, 3.6f, m4Mul(m4Translation(3.0f, 5.3f, 0.0f), m4RotationZ(-0.55f)));
    pm.get(m.towerSteel).addCylinder(1.1f, 1.1f, 6.0f, 24, m4Translation(0.0f, 6.0f, 0.0f));
    for (const Vec2& xz : {Vec2{-5.6f, 0.0f}, Vec2{5.6f, 0.0f}, Vec2{0.0f, 5.6f}, Vec2{0.0f, -5.6f}}) {
        pm.get(m.towerDark).addBeam({xz.x * 1.3f, 3.3f, xz.y * 1.3f}, {xz.x * 0.6f, 9.2f, xz.y * 0.6f}, 0.45f, 0.45f);
    }

    pm.finish(scene, {0.0f, 0.0f, 0.0f}, "table-");
}

// ---------------------------------------------------------------------------
// Umbilical tower, hammerhead crane and swing arms
// ---------------------------------------------------------------------------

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

float buildTower(Scene* scene, Materials& m) {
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

    pm.finish(scene, {TOWER_CENTER_X, 0.0f, TOWER_CENTER_Z}, "tower-");
    return topY + 17.0f;
}

// ---------------------------------------------------------------------------
// Building / signage helpers
// ---------------------------------------------------------------------------

Material* ledSignMaterial(TextureAsset* asset, float intensity = 2.2f, const std::string& name = "led-sign") {
    return material(name)
        .color("#000000").roughness(0.46f).metallic(0.05f)
        .emissive("#ffffff").emissiveIntensity(intensity)
        .baseColor(asset).emissiveMap(asset)
        .side("double").shadows(false, true).detail(0.1f, 8.0f).build();
}

Mesh* signBoard(TextureAsset* asset, float x, float y, float z, float w, float h,
                const std::string& name = "sign-board") {
    Material* mat = material(name)
        .color("#ffffff").roughness(0.5f).metallic(0.1f)
        .baseColor(asset).side("double").shadows(false, true).build();
    return new Mesh(new Geometry(quadGeometry({x, y, z}, {w, 0.0f, 0.0f}, {0.0f, h, 0.0f})), mat, name, false, true);
}

Mesh* worldSign(TextureAsset* asset, const Vec3& center, const Vec3& u, const Vec3& v,
                float intensity = 2.2f, const std::string& name = "world-sign") {
    return new Mesh(new Geometry(quadGeometry(center, u, v)), ledSignMaterial(asset, intensity, name), name, false, true);
}

// ---------------------------------------------------------------------------
// Integration hangar and mission-control annex
// ---------------------------------------------------------------------------

void buildHangar(Scene* scene, Materials& m) {
    PartMap pm;
    const float L = 58.0f, D = 30.0f, WALL = 24.0f;
    const float cx = -88.0f, cz = -72.0f, baseY = 0.035f;
    const auto T = [](float x, float y, float z) { return m4Translation(x, y, z); };
    // Concrete aprons under the hall and annex.
    pm.get(m.apron).addBox(L + 5.0f, 0.8f, D + 5.0f, T(0.0f, -0.4f, 0.0f));
    pm.get(m.apron).addBox(31.0f, 0.8f, 24.0f, T(L / 2.0f + 14.0f, -0.4f, 6.0f));
    // Main hall.
    pm.get(m.buildingWhite).addBox(L, WALL, D, T(0.0f, WALL / 2.0f, 0.0f));
    pm.get(m.roofGray).add(vaultGeometry(L, D / 2.0f + 0.15f, 28), T(0.0f, WALL, 0.0f));
    pm.get(m.buildingWhite).add(vaultCapGeometry(D / 2.0f + 0.15f, 28, 1.0f), T(L / 2.0f, WALL, 0.0f));
    pm.get(m.buildingWhite).add(vaultCapGeometry(D / 2.0f + 0.15f, 28, -1.0f), T(-L / 2.0f, WALL, 0.0f));
    // Roof ribs.
    for (float x = -L / 2.0f + 4.0f; x < L / 2.0f; x += 6.0f) {
        pm.get(m.buildingGray).add(vaultGeometry(0.42f, D / 2.0f + 0.32f, 24), T(x, WALL, 0.0f));
    }
    // Giant sliding door.
    pm.get(m.buildingGray).addBox(21.0f, 19.2f, 0.4f, T(0.0f, 9.6f, D / 2.0f + 0.14f));
    for (int i = -3; i <= 3; i++) {
        pm.get(m.darkTrim).addBox(0.28f, 19.2f, 0.25f, T(float(i) * 3.0f, 9.6f, D / 2.0f + 0.36f));
    }
    pm.get(m.hazardYellow).addBox(21.2f, 0.85f, 0.5f, T(0.0f, 19.55f, D / 2.0f + 0.3f));
    pm.get(m.hazardYellow).addBox(21.2f, 0.55f, 0.5f, T(0.0f, 0.28f, D / 2.0f + 0.3f));
    // Strip windows on the front and side walls.
    pm.get(m.glassDark).addBox(9.0f, 2.8f, 0.18f, T(-21.5f, 15.5f, D / 2.0f + 0.1f));
    pm.get(m.glassDark).addBox(9.0f, 2.8f, 0.18f, T(21.5f, 15.5f, D / 2.0f + 0.1f));
    for (float s : {-1.0f, 1.0f}) {
        pm.get(m.glassDark).addBox(0.18f, 2.4f, 20.0f, T(s * (L / 2.0f + 0.06f), 16.2f, 0.0f));
        for (float z = -8.0f; z <= 8.0f; z += 4.0f) {
            pm.get(m.darkTrim).addBox(0.24f, 2.7f, 0.16f, T(s * (L / 2.0f + 0.1f), 16.2f, z));
        }
    }
    // Painted band, vent stacks and roof plant.
    pm.get(m.paintOrange).addBox(L + 0.2f, 1.1f, 0.24f, T(0.0f, 20.7f, D / 2.0f + 0.12f));
    pm.get(m.paintOrange).addBox(0.24f, 1.1f, D + 0.2f, T(-(L / 2.0f + 0.1f), 20.7f, 0.0f));
    pm.get(m.paintOrange).addBox(0.24f, 1.1f, D + 0.2f, T(L / 2.0f + 0.1f, 20.7f, 0.0f));
    for (float x : {-17.0f, -8.0f, 0.0f, 8.0f, 17.0f}) {
        pm.get(m.buildingGray).addBox(3.2f, 2.2f, 4.2f, T(x, WALL + D / 2.0f + 0.6f, 0.0f));
        pm.get(m.darkTrim).addCylinder(0.42f, 0.36f, 1.5f, 14, T(x + 1.0f, WALL + D / 2.0f + 2.3f, 0.8f));
    }
    // Wall lamps.
    for (float x : {-13.5f, 13.5f}) {
        pm.get(m.lampWarm).addBox(1.3f, 0.25f, 0.28f, T(x, 15.8f, D / 2.0f + 0.34f));
    }
    // Annex (mission control) attached on the +X side, set slightly forward.
    pm.get(m.buildingWhite).addBox(26.0f, 9.4f, 19.0f, T(L / 2.0f + 14.0f, 4.7f, 6.0f));
    pm.get(m.roofGray).addBox(26.8f, 0.55f, 19.8f, T(L / 2.0f + 14.0f, 9.65f, 6.0f));
    pm.get(m.glassDark).addBox(22.0f, 2.6f, 0.2f, T(L / 2.0f + 14.0f, 5.9f, 15.58f));
    pm.get(m.darkTrim).addBox(23.0f, 0.24f, 0.3f, T(L / 2.0f + 14.0f, 7.35f, 15.62f));
    for (float x = L / 2.0f + 5.0f; x <= L / 2.0f + 23.0f; x += 4.5f) {
        pm.get(m.darkTrim).addBox(0.2f, 2.7f, 0.25f, T(x, 5.9f, 15.66f));
    }
    // Antenna dishes and roof rails.
    struct Dish { float dx, dz, s; };
    for (const Dish& d : {Dish{-7.0f, 1.0f, 1.0f}, Dish{4.0f, -3.0f, 0.75f}}) {
        const float ax = L / 2.0f + 14.0f + d.dx, az = 6.0f + d.dz;
        pm.get(m.rawSteel).addCylinder(0.22f, 0.18f, 2.6f, 10, T(ax, 11.2f, az));
        pm.get(m.tankWhite2).add(latheGeometry({{0.24f, 0.0f}, {0.85f, 0.45f}, {1.2f, 0.75f}}, 24, false),
            m4Mul(m4Translation(ax, 12.8f, az), m4Mul(m4RotationX(-0.9f), m4RotationY(0.5f * d.s))));
        pm.get(m.darkTrim).addCylinder(0.06f, 0.06f, 1.2f, 8, m4Mul(m4Translation(ax, 12.7f, az), m4RotationX(-0.9f)));
    }
    for (float s : {-1.0f, 1.0f}) {
        pm.get(m.hazardYellow).addBeam({L / 2.0f + 2.0f, 10.35f, 6.0f + s * 9.2f},
                                       {L / 2.0f + 26.0f, 10.35f, 6.0f + s * 9.2f}, 0.12f, 0.12f);
        for (float x = L / 2.0f + 2.0f; x <= L / 2.0f + 26.0f; x += 4.0f) {
            pm.get(m.towerSteel).addBox(0.09f, 1.0f, 0.09f, T(x, 9.95f, 6.0f + s * 9.2f));
        }
    }

    const std::vector<Mesh*> meshes = pm.finish(scene, {cx, baseY, cz}, "hangar-");
    for (Mesh* mesh : meshes) mesh->rotation = {0.0f, 0.22f, 0.0f};

    // Facade graphics (local +Z face, rotated with the hall).
    TextDecalOptions logoOpts;
    logoOpts.width = 1600; logoOpts.height = 320;
    logoOpts.font = "900 190px \"Helvetica Neue\", Arial, sans-serif";
    logoOpts.fill = "#0e1826";
    TextureAsset* logo = textDecal("LONG ASCENT", logoOpts);
    bleedTexture(logo, "#0e1826");
    Mesh* logoMesh = new Mesh(new Geometry(quadGeometry({0.0f, 22.5f, 15.18f}, {14.0f, 0.0f, 0.0f}, {0.0f, 2.5f, 0.0f})),
        decalMaterial(logo, "hangar-logo"), "hangar-logo", false, true);
    logoMesh->position = {cx, baseY, cz};
    logoMesh->rotation = {0.0f, 0.22f, 0.0f};
    scene->add(logoMesh);

    TextDecalOptions subOpts;
    subOpts.width = 1400; subOpts.height = 140;
    subOpts.font = "700 86px \"Helvetica Neue\", Arial, sans-serif";
    subOpts.fill = "#1a2431";
    TextureAsset* sub = textDecal("MERIDIAN LAUNCH COMPLEX", subOpts);
    bleedTexture(sub, "#1a2431");
    Mesh* subMesh = new Mesh(new Geometry(quadGeometry({0.0f, 21.25f, 15.15f}, {8.6f, 0.0f, 0.0f}, {0.0f, 0.84f, 0.0f})),
        decalMaterial(sub, "hangar-sub"), "hangar-sub", false, true);
    subMesh->position = {cx, baseY, cz};
    subMesh->rotation = {0.0f, 0.22f, 0.0f};
    scene->add(subMesh);
    // Illuminated operations sign over the door.
    LightSignOptions opsOpts;
    opsOpts.width = 1024; opsOpts.height = 160; opsOpts.fill = "#ffb25c"; opsOpts.tracking = 3.0f;
    TextureAsset* ops = lightSignTexture("PAD 01 · GO FOR LAUNCH", opsOpts);
    Mesh* opsMesh = signBoard(ops, 0.0f, 20.7f, 15.42f, 12.5f, 1.05f, "hangar-ops-sign");
    opsMesh->position = {cx, baseY, cz};
    opsMesh->rotation = {0.0f, 0.22f, 0.0f};
    scene->add(opsMesh);
}

// ---------------------------------------------------------------------------
// Propellant farm, water tower, lightning masts and floodlights
// ---------------------------------------------------------------------------

struct TankOpts {
    float x = 0.0f, z = 0.0f, radius = 7.0f;
    Material* bandMat = nullptr;
    std::string label;
    std::string signColor = "#ffffff";
};

void buildTank(Scene* scene, Materials& m, const TankOpts& o) {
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
    pm.finish(scene, base, "tank-" + o.label + "-");

    // Sign fixed to a small frame in front of the legs.
    const float zSign = radius * 0.86f + 0.15f;
    PartMap pmSign;
    pmSign.get(m.towerDark).addBox(4.2f, 2.1f, 0.22f, m4Translation(0.0f, 4.3f, zSign - 0.14f));
    for (float sx : {-1.9f, 1.9f}) {
        pmSign.get(m.towerSteel).addBox(0.14f, 3.6f, 0.14f, m4Translation(sx, 2.4f, zSign - 0.2f));
    }
    pmSign.finish(scene, base, "tank-sign-frame-" + o.label + "-");
    LightSignOptions signOpts;
    signOpts.width = 512; signOpts.height = 224; signOpts.fill = o.signColor; signOpts.tracking = 6.0f;
    TextureAsset* signTex = lightSignTexture(o.label, signOpts);
    scene->add(worldSign(signTex, {o.x, 4.3f, o.z + zSign}, {4.0f, 0.0f, 0.0f}, {0.0f, 1.9f, 0.0f},
                         1.25f, "tank-sign-" + o.label));
}

void buildTankFarm(Scene* scene, Materials& m) {
    TankOpts lox;
    lox.x = 68.0f; lox.z = -8.0f; lox.radius = 7.0f; lox.bandMat = m.tankBlue2;
    lox.label = "LOX"; lox.signColor = "#b9e2ff";
    buildTank(scene, m, lox);
    TankOpts ch4;
    ch4.x = 85.0f; ch4.z = 7.0f; ch4.radius = 7.5f; ch4.bandMat = m.tankOrange;
    ch4.label = "CH4"; ch4.signColor = "#ffc08c";
    buildTank(scene, m, ch4);
}

void buildWaterTower(Scene* scene, Materials& m) {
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

    pm.finish(scene, {96.0f, 0.04f, 40.0f}, "water-tower-");
    // Facility sign on the legs facing the pad.
    LightSignOptions signOpts;
    signOpts.width = 512; signOpts.height = 224; signOpts.fill = "#bfe3ff"; signOpts.tracking = 6.0f;
    TextureAsset* signTex = lightSignTexture("H2O", signOpts);
    scene->add(worldSign(signTex, {96.0f, 5.0f, 46.4f}, {4.0f, 0.0f, 0.0f}, {0.0f, 1.9f, 0.0f}, 1.2f, "water-tower-sign"));
    PartMap pmSign;
    pmSign.get(m.towerDark).addBox(4.3f, 2.15f, 0.24f, m4Translation(96.0f, 5.0f, 46.24f));
    for (float sx : {-1.9f, 1.9f}) {
        pmSign.get(m.towerSteel).addBox(0.14f, 4.0f, 0.14f, m4Translation(96.0f + sx, 2.6f, 46.2f));
    }
    pmSign.finish(scene, {0.0f, 0.0f, 0.0f}, "water-tower-sign-frame-");
}

Vec3 buildLightningMast(Scene* scene, Materials& m, float x, float z, float height) {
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
    pm.finish(scene, {x, baseY, z}, "mast-");
    return {x, baseY + height + 5.5f, z};
}

std::vector<Vec3> buildLightningProtection(Scene* scene, Materials& m) {
    std::vector<Vec3> tops;
    const float masts[3][3] = {{-78.0f, -42.0f, 103.0f}, {82.0f, -48.0f, 107.0f}, {2.0f, -138.0f, 101.0f}};
    for (const auto& mst : masts) {
        tops.push_back(buildLightningMast(scene, m, mst[0], mst[1], mst[2]));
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
    pm.finish(scene, {0.0f, 0.0f, 0.0f}, "overhead-");
    return tops;
}

void buildFloodlight(Scene* scene, Materials& m, float x, float z, float yaw, float height = 27.0f) {
    PartMap pm;
    pm.get(m.apron).addBox(2.2f, 0.55f, 2.2f, m4Translation(0.0f, 0.27f, 0.0f));
    pm.get(m.towerSteel).addCylinder(0.42f, 0.3f, height, 18, m4Translation(0.0f, 0.6f + height / 2.0f, 0.0f));
    pm.get(m.towerSteel).addBox(0.72f, 0.14f, 0.72f, m4Translation(0.0f, 0.85f, 0.0f));
    // Ladder cage.
    for (float sx : {-0.16f, 0.16f}) {
        pm.get(m.rawSteel).addBox(0.05f, height - 2.0f, 0.05f, m4Translation(sx, height * 0.5f, 0.5f));
    }
    for (float y = 2.0f; y < height - 1.0f; y += 1.5f) {
        pm.get(m.rawSteel).addBox(0.36f, 0.05f, 0.05f, m4Translation(0.0f, y, 0.5f));
    }
    // Lamp truss.
    const float barY = height + 0.25f;
    pm.get(m.towerDark).addBox(7.0f, 0.32f, 0.5f, m4Translation(0.0f, barY, 0.1f));
    pm.get(m.towerDark).addBeam({-2.2f, barY - 0.2f, 0.0f}, {0.0f, barY - 1.7f, 0.1f}, 0.12f, 0.12f);
    pm.get(m.towerDark).addBeam({2.2f, barY - 0.2f, 0.0f}, {0.0f, barY - 1.7f, 0.1f}, 0.12f, 0.12f);
    for (int i = 0; i < 6; i++) {
        const float lx = -2.85f + float(i) * 1.14f;
        pm.get(m.towerDark).addBox(0.94f, 0.64f, 0.62f, m4Translation(lx, barY + 0.38f, 0.26f));
        pm.get(m.lampWarm).addBox(0.8f, 0.5f, 0.12f, m4Translation(lx, barY + 0.38f, 0.63f));
    }
    const float baseY = std::max(terrainHeight(x, z), 0.0f);
    const std::vector<Mesh*> meshes = pm.finish(scene, {x, baseY, z}, "floodlight-");
    for (Mesh* mesh : meshes) mesh->rotation = {0.0f, yaw, 0.0f};
}

// ---------------------------------------------------------------------------
// Vehicles and ground support equipment
// ---------------------------------------------------------------------------

void addWheel(PartMap& pm, Materials& m, float x, float z, float y, float radius = 0.55f,
              float width = 0.42f, bool dual = false) {
    const Mat4 rot = m4RotationZ(-PI / 2.0f);
    pm.get(m.tire).add(cylinderGeometry(radius, radius, width, 24, true), m4Mul(m4Translation(x, y + radius, z), rot));
    pm.get(m.truckSteel).add(cylinderGeometry(radius * 0.5f, radius * 0.5f, width + 0.04f, 20, true),
                             m4Mul(m4Translation(x, y + radius, z), rot));
    if (dual) {
        const float signX = x > 0 ? 1.0f : (x < 0 ? -1.0f : 0.0f);
        const float x2 = x + signX * (width + 0.06f);
        pm.get(m.tire).add(cylinderGeometry(radius, radius, width, 24, true), m4Mul(m4Translation(x2, y + radius, z), rot));
        pm.get(m.truckSteel).add(cylinderGeometry(radius * 0.5f, radius * 0.5f, width + 0.04f, 20, true),
                                 m4Mul(m4Translation(x2, y + radius, z), rot));
    }
}

void buildTanker(Scene* scene, Materials& m, const Vec3& position, float yaw, const std::string& name,
                 Material* accent = nullptr) {
    PartMap pm;
    Material* paint = accent ? accent : m.truckWhite;
    const auto T = [](float x, float y, float z) { return m4Translation(x, y, z); };
    // Chassis and frame rails.
    pm.get(m.darkTrim).addBox(2.3f, 0.34f, 9.3f, T(0.0f, 1.05f, 0.1f));
    for (float sx : {-0.82f, 0.82f}) {
        pm.get(m.truckSteel).addBox(0.14f, 0.4f, 9.2f, T(sx, 0.86f, 0.1f));
    }
    // Tractor cab and hood.
    pm.get(paint).addBox(2.42f, 2.3f, 2.2f, T(0.0f, 2.1f, -3.65f));
    pm.get(paint).addBox(2.36f, 1.25f, 1.25f, T(0.0f, 1.54f, -5.0f));
    pm.get(m.glassDark).addBox(2.12f, 0.82f, 0.09f, T(0.0f, 2.5f, -4.78f));
    for (float sx : {-1.0f, 1.0f}) {
        pm.get(m.glassDark).addBox(0.06f, 0.72f, 1.0f, T(sx * 1.19f, 2.45f, -3.55f));
        pm.get(m.darkTrim).addBox(0.18f, 0.42f, 0.1f, T(sx * 1.38f, 2.35f, -4.55f));
        pm.get(m.darkTrim).addBox(0.1f, 0.08f, 0.35f, T(sx * 1.28f, 2.55f, -4.55f));
    }
    pm.get(m.darkTrim).addBox(1.3f, 0.46f, 0.1f, T(0.0f, 1.72f, -5.62f));
    for (int i = -2; i <= 2; i++) {
        pm.get(m.truckSteel).addBox(0.08f, 0.4f, 0.12f, T(float(i) * 0.26f, 1.72f, -5.66f));
    }
    pm.get(m.darkTrim).addBox(2.46f, 0.34f, 0.3f, T(0.0f, 0.85f, -5.75f));
    for (float sx : {-0.88f, 0.88f}) {
        pm.get(m.lampWarm).addBox(0.38f, 0.2f, 0.08f, T(sx, 1.33f, -5.69f));
    }
    for (float sx : {-0.65f, 0.0f, 0.65f}) {
        pm.get(m.lampWarm).addBox(0.16f, 0.09f, 0.14f, T(sx, 3.3f, -4.6f));
    }
    pm.get(paint).addBox(2.3f, 0.55f, 0.2f, T(0.0f, 1.0f, -3.0f));
    // Cylindrical cargo tank with bands, walkway and rear ladder.
    Material* tankMat = m.tankWhite2;
    const Mat4 rx = m4RotationX(PI / 2.0f);
    pm.get(tankMat).add(cylinderGeometry(1.12f, 1.12f, 6.4f, 40, true), m4Mul(T(0.0f, 2.42f, 1.45f), rx));
    pm.get(m.tankOrange).add(cylinderGeometry(1.145f, 1.145f, 0.36f, 40, false), m4Mul(T(0.0f, 2.42f, -0.35f), rx));
    pm.get(m.tankBlue2).add(cylinderGeometry(1.145f, 1.145f, 0.46f, 40, false), m4Mul(T(0.0f, 2.42f, 3.1f), rx));
    pm.get(m.rawSteel).add(cylinderGeometry(1.16f, 1.16f, 0.12f, 40, false), m4Mul(T(0.0f, 2.42f, -1.72f), rx));
    pm.get(m.rawSteel).add(cylinderGeometry(1.16f, 1.16f, 0.12f, 40, false), m4Mul(T(0.0f, 2.42f, 4.62f), rx));
    pm.get(m.darkTrim).addBox(0.82f, 0.07f, 5.0f, T(0.0f, 3.58f, 1.5f));
    pm.get(m.darkTrim).addBox(0.07f, 0.7f, 0.07f, T(0.55f, 3.9f, -0.5f));
    pm.get(m.darkTrim).addBox(0.07f, 0.7f, 0.07f, T(0.55f, 3.9f, 3.4f));
    pm.get(m.darkTrim).addBox(0.07f, 0.07f, 3.9f, T(0.55f, 4.25f, 1.45f));
    for (float z = -1.2f; z <= 4.0f; z += 0.45f) {
        pm.get(m.truckSteel).addBox(0.05f, 0.04f, 0.32f, T(0.93f, 0.98f, z));
    }
    // Rear bumper and hoses.
    pm.get(m.darkTrim).addBox(2.35f, 0.28f, 0.28f, T(0.0f, 0.95f, 4.92f));
    pm.get(m.darkTrim).addBox(0.16f, 0.42f, 0.1f, T(-1.06f, 1.1f, 4.96f));
    pm.get(m.darkTrim).addBox(0.16f, 0.42f, 0.1f, T(1.06f, 1.1f, 4.96f));
    for (int i = 0; i < 5; i++) {
        pm.get(m.truckSteel).addBox(0.06f, 0.06f, 0.6f, T(0.0f, 0.35f + float(i) * 0.2f, 4.85f));
    }
    // Wheels: steering axle, drive axle, trailer axle.
    for (float sx : {-1.13f, 1.13f}) {
        addWheel(pm, m, sx, -4.4f, 0.0f);
        addWheel(pm, m, sx, 1.85f, 0.0f, 0.55f, 0.42f, true);
        addWheel(pm, m, sx, 3.45f, 0.0f, 0.55f, 0.42f, true);
    }
    // Side under-run guards and tanks.
    pm.get(m.darkTrim).addBox(0.08f, 0.45f, 2.6f, T(-1.22f, 1.0f, 0.2f));
    pm.get(m.darkTrim).addBox(0.08f, 0.45f, 2.6f, T(1.22f, 1.0f, 0.2f));
    const std::vector<Mesh*> meshes = pm.finish(scene, {0.0f, 0.0f, 0.0f}, name + "-");
    for (Mesh* mesh : meshes) {
        mesh->position = position;
        mesh->rotation = {0.0f, yaw, 0.0f};
    }
}

void buildPickup(Scene* scene, Materials& m, const Vec3& position, float yaw, const std::string& name,
                 Material* accent = nullptr) {
    PartMap pm;
    Material* paint = accent ? accent : m.truckWhite;
    const auto T = [](float x, float y, float z) { return m4Translation(x, y, z); };
    pm.get(m.darkTrim).addBox(1.84f, 0.28f, 4.9f, T(0.0f, 0.72f, 0.0f));
    pm.get(paint).addBox(1.9f, 0.72f, 4.8f, T(0.0f, 1.12f, 0.0f));
    // Cab.
    pm.get(paint).addBox(1.86f, 0.95f, 2.1f, T(0.0f, 1.85f, -0.45f));
    pm.get(m.glassDark).addBox(1.7f, 0.66f, 0.07f, T(0.0f, 1.98f, -1.52f));
    for (float sx : {-1.0f, 1.0f}) {
        pm.get(m.glassDark).addBox(0.05f, 0.58f, 1.05f, T(sx * 0.925f, 1.98f, -0.45f));
    }
    pm.get(m.glassDark).addBox(1.7f, 0.58f, 0.07f, T(0.0f, 1.98f, 0.61f));
    // Bed.
    pm.get(m.darkTrim).addBox(1.75f, 0.06f, 2.1f, T(0.0f, 1.5f, 1.32f));
    for (float sx : {-1.0f, 1.0f}) {
        pm.get(paint).addBox(0.1f, 0.5f, 2.1f, T(sx * 0.9f, 1.75f, 1.32f));
    }
    pm.get(paint).addBox(1.9f, 0.5f, 0.1f, T(0.0f, 1.75f, 2.38f));
    pm.get(m.truckSteel).addBox(1.5f, 0.28f, 0.5f, T(0.0f, 1.72f, 0.95f));
    // Roof beacon and lights.
    pm.get(m.lampWarm).addBox(0.34f, 0.14f, 0.2f, T(0.0f, 2.4f, -0.55f));
    for (float sx : {-0.62f, 0.62f}) {
        pm.get(m.lampWarm).addBox(0.32f, 0.18f, 0.08f, T(sx, 1.22f, -2.42f));
        pm.get(m.lampRed).addBox(0.26f, 0.16f, 0.08f, T(sx, 1.22f, 2.44f));
    }
    pm.get(m.darkTrim).addBox(1.86f, 0.26f, 0.2f, T(0.0f, 0.74f, -2.5f));
    pm.get(m.darkTrim).addBox(1.86f, 0.26f, 0.2f, T(0.0f, 0.74f, 2.48f));
    pm.get(m.darkTrim).addBox(0.55f, 0.28f, 0.08f, T(0.0f, 1.25f, -2.43f));
    for (float sx : {-0.94f, 0.94f}) {
        addWheel(pm, m, sx, -1.55f, 0.0f, 0.45f, 0.32f);
        addWheel(pm, m, sx, 1.55f, 0.0f, 0.45f, 0.32f);
    }
    // Mirrors and a roof rack.
    for (float sx : {-1.0f, 1.0f}) {
        pm.get(m.darkTrim).addBox(0.16f, 0.2f, 0.08f, T(sx * 1.05f, 1.95f, -1.38f));
    }
    pm.get(m.darkTrim).addBox(1.4f, 0.07f, 1.5f, T(0.0f, 2.37f, -0.45f));
    const std::vector<Mesh*> meshes = pm.finish(scene, {0.0f, 0.0f, 0.0f}, name + "-");
    for (Mesh* mesh : meshes) {
        mesh->position = position;
        mesh->rotation = {0.0f, yaw, 0.0f};
    }
}

void buildGroundSupport(Scene* scene, Materials& m) {
    // Fuel tanker descending the service road toward the pad.
    buildTanker(scene, m, {44.0f, 0.028f, 55.0f}, -0.88f, "tanker");
    // White utility pickups parked on the apron.
    buildPickup(scene, m, {19.5f, 0.02f, 53.5f}, 1.35f, "pickup-a");
    buildPickup(scene, m, {58.0f, 0.027f, 35.5f}, -0.55f, "pickup-b");
    // Equipment containers and cable reels near the apron edge.
    PartMap pm;
    pm.get(m.truckOrange).addBox(6.1f, 2.6f, 2.44f, m4Mul(m4Translation(47.0f, 1.32f, 27.0f), m4RotationY(0.2f)));
    pm.get(m.truckWhite).addBox(6.1f, 2.6f, 2.44f, m4Mul(m4Translation(48.2f, 4.02f, 27.5f), m4RotationY(0.2f)));
    pm.get(m.truckSteel).addBox(6.0f, 0.16f, 2.42f, m4Mul(m4Translation(47.0f, 2.54f, 27.0f), m4RotationY(0.2f)));
    pm.get(m.buildingGray).addBox(2.4f, 2.2f, 2.4f, m4Mul(m4Translation(55.0f, 1.12f, 34.5f), m4RotationY(-0.35f)));
    pm.get(m.hazardYellow).addBox(2.2f, 0.7f, 1.4f, m4Mul(m4Translation(51.8f, 0.37f, 34.0f), m4RotationY(0.1f)));
    // Cable reels.
    for (const Vec2& reel : {Vec2{43.0f, 34.0f}, Vec2{45.8f, 36.2f}}) {
        pm.get(m.darkTrim).add(cylinderGeometry(1.6f, 1.6f, 0.45f, 28, true),
            m4Mul(m4Translation(reel.x, 1.66f, reel.y), m4RotationZ(-PI / 2.0f)));
        pm.get(m.towerSteel).add(cylinderGeometry(0.35f, 0.35f, 1.25f, 16, true),
            m4Mul(m4Translation(reel.x, 1.66f, reel.y), m4RotationZ(-PI / 2.0f)));
    }
    pm.finish(scene, {0.0f, 0.0f, 0.0f}, "gse-");
}

// ---------------------------------------------------------------------------
// Terrain mesh and shoreline height map
// ---------------------------------------------------------------------------

Geometry buildTerrainGeometry() {
    const float halfX = 6000.0f, halfZ = 6500.0f, cx = 0.0f, cz = -900.0f;
    const int segX = 420, segZ = 380;
    Geometry g;
    const size_t verts = size_t(segX + 1) * size_t(segZ + 1);
    g.positions.resize(verts * 3);
    g.normals.resize(verts * 3);
    g.uvs.resize(verts * 2);
    g.tangents.resize(verts * 4);
    g.indices.resize(size_t(segX) * size_t(segZ) * 6);
    const float stepX = (halfX * 2.0f) / float(segX), stepZ = (halfZ * 2.0f) / float(segZ);
    size_t p = 0, t = 0, u = 0;
    for (int j = 0; j <= segZ; j++) {
        const float z = cz - halfZ + float(j) * stepZ;
        for (int i = 0; i <= segX; i++) {
            const float x = cx - halfX + float(i) * stepX;
            const float y = terrainHeight(x, z);
            g.positions[p++] = x; g.positions[p++] = y; g.positions[p++] = z;
            g.uvs[u++] = x / 100.0f; g.uvs[u++] = z / 100.0f;
            g.tangents[t++] = 1; g.tangents[t++] = 0; g.tangents[t++] = 0; g.tangents[t++] = 1;
        }
    }
    // Normals from height differences.
    p = 0;
    for (int j = 0; j <= segZ; j++) {
        const float z = cz - halfZ + float(j) * stepZ;
        for (int i = 0; i <= segX; i++) {
            const float x = cx - halfX + float(i) * stepX;
            const float e = 12.0f;
            const float hL = terrainHeight(x - e, z), hR = terrainHeight(x + e, z);
            const float hD = terrainHeight(x, z - e), hU = terrainHeight(x, z + e);
            const float nx = hL - hR, nz = hD - hU, ny = 2.0f * e;
            float l = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (l == 0.0f) l = 1.0f;
            g.normals[p++] = nx / l; g.normals[p++] = ny / l; g.normals[p++] = nz / l;
        }
    }
    size_t k = 0;
    for (int j = 0; j < segZ; j++) {
        for (int i = 0; i < segX; i++) {
            const uint32_t a = uint32_t(j * (segX + 1) + i);
            const uint32_t b = uint32_t((j + 1) * (segX + 1) + i);
            const uint32_t c = a + 1, d = b + 1;
            // Triangle winding chosen for +Y normals.
            g.indices[k++] = a; g.indices[k++] = b; g.indices[k++] = d;
            g.indices[k++] = a; g.indices[k++] = d; g.indices[k++] = c;
        }
    }
    return g;
}

TextureAsset* buildShoreHeightMap() {
    const int resolution = SHORE_RESOLUTION;
    std::vector<uint8_t> data(size_t(resolution) * size_t(resolution) * 4, 0);
    const float span = SHORE_MAX_H - SHORE_MIN_H;
    for (int j = 0; j < resolution; j++) {
        const float z = SHORE_Z0 + (float(j) / float(resolution)) * SHORE_DEPTH;
        for (int i = 0; i < resolution; i++) {
            const float x = SHORE_X0 + (float(i) / float(resolution)) * SHORE_WIDTH;
            const float n = clampf((terrainHeight(x, z) - SHORE_MIN_H) / span, 0.0f, 1.0f);
            const size_t o = (size_t(j) * size_t(resolution) + size_t(i)) * 4;
            const uint8_t v = uint8_t(std::round(n * 255.0f));
            data[o] = v;
            data[o + 1] = v;
            data[o + 2] = v;
            data[o + 3] = 255;
        }
    }
    return makeTextureAsset(resolution, resolution, std::move(data), false, true, "meridian-shore-height");
}

// ---------------------------------------------------------------------------
// Site paving: hardstand, approach apron, equipment yard, parking and pads
// ---------------------------------------------------------------------------

void buildSitePaving(Scene* scene, Materials& m) {
    PartMap pm;
    // Approach apron in front of the stairs, reaching the service road.
    pm.get(m.apron).addBox(39.0f, 0.25f, 25.0f, m4Translation(5.0f, -0.107f, 48.5f));
    // Equipment yard east of the road.
    pm.get(m.apron).addBox(28.0f, 0.22f, 18.0f, m4Translation(50.0f, -0.085f, 31.0f));
    // Asphalt bay for the fuel tanker.
    pm.get(m.road).addBox(16.0f, 0.2f, 21.0f, m4Translation(44.0f, -0.074f, 53.5f));
    // Pads beneath the propellant spheres and the water tower.
    struct Pad { float x, z, r; };
    for (const Pad& pad : {Pad{68.0f, -8.0f, 12.5f}, Pad{85.0f, 7.0f, 13.0f}, Pad{96.0f, 40.0f, 11.5f}}) {
        pm.get(m.apron).addCylinder(pad.r, pad.r, 0.24f, 48, m4Translation(pad.x, -0.082f, pad.z));
    }
    // Low kerbs around the tanker bay.
    pm.get(m.buildingGray).addBox(16.3f, 0.28f, 0.3f, m4Translation(44.0f, 0.12f, 42.9f));
    pm.get(m.buildingGray).addBox(16.3f, 0.28f, 0.3f, m4Translation(44.0f, 0.12f, 64.1f));
    pm.get(m.hazardYellow).addBox(16.3f, 0.05f, 0.34f, m4Translation(44.0f, 0.28f, 42.9f));
    pm.get(m.hazardYellow).addBox(16.3f, 0.05f, 0.34f, m4Translation(44.0f, 0.28f, 64.1f));
    // Painted parking stalls in the tanker bay.
    for (int i = -1; i <= 1; i++) {
        pm.get(m.hazardYellow).addBox(0.14f, 0.012f, 7.0f, m4Translation(37.5f + float(i) * 3.2f, 0.024f, 59.0f));
    }
    pm.finish(scene, {0.0f, 0.0f, 0.0f}, "paving-");
}

// ---------------------------------------------------------------------------
// Coastal scrub and rock scatter around the complex
// ---------------------------------------------------------------------------

bool scatterBlocked(float x, float z) {
    if (std::hypot(x, z) < 58.0f) return true;
    if (x > -16.0f && x < 28.0f && z > 32.0f && z < 64.0f) return true;
    if (z > 34.0f && z < 330.0f && std::abs(x - roadCenterX(z)) < 9.0f) return true;
    if (std::hypot(x - 44.0f, z - 53.5f) < 13.0f) return true;
    if (x > 35.0f && x < 65.0f && z > 21.0f && z < 41.0f) return true;
    if (std::hypot(x - 50.0f, z - 31.0f) < 17.0f) return true;
    {
        const float tanks[3][3] = {{68.0f, -8.0f, 17.0f}, {85.0f, 7.0f, 17.0f}, {96.0f, 40.0f, 16.0f}};
        for (const auto& t : tanks) {
            if (std::hypot(x - t[0], z - t[1]) < t[2]) return true;
        }
    }
    if (std::hypot(x + 88.0f, z + 72.0f) < 47.0f) return true;
    {
        const float masts[3][2] = {{-78.0f, -42.0f}, {82.0f, -48.0f}, {2.0f, -138.0f}};
        for (const auto& mst : masts) {
            if (std::hypot(x - mst[0], z - mst[1]) < 8.0f) return true;
        }
    }
    {
        const float floods[2][2] = {{-68.0f, 34.0f}, {72.0f, 35.0f}};
        for (const auto& f : floods) {
            if (std::hypot(x - f[0], z - f[1]) < 7.0f) return true;
        }
    }
    // Keep the immediate foreground of each camera clear.
    for (const CameraPreset& p : cameraPresets()) {
        const float r = (p.id == "launch" || p.id == "tower") ? 34.0f : (p.id == "hero" ? 26.0f : 22.0f);
        if (std::hypot(x - p.position.x, z - p.position.z) < r) return true;
    }
    return false;
}

struct MatBuilders {
    std::vector<std::pair<Material*, MeshBuilder*>> list;

    MeshBuilder& forMat(Material* mat) {
        for (auto& kv : list) {
            if (kv.first == mat) return *kv.second;
        }
        MeshBuilder* b = new MeshBuilder(mat ? mat->name : std::string("material"));
        list.emplace_back(mat, b);
        return *b;
    }
};

void buildGroundCover(Scene* scene, Materials& m) {
    Rng rng(90210u);
    MatBuilders builders;
    const Geometry geo = grassClumpGeometry(3);
    struct Region {
        float x0, x1, z0, z1;
        int target;
        float wMin, wMax, hMin, hMax;
    };
    const Region regions[3] = {
        {-240.0f, 240.0f, -150.0f, 250.0f, 10500, 1.15f, 2.75f, 0.55f, 1.35f},
        {-560.0f, 560.0f, -470.0f, 470.0f, 5600, 1.35f, 3.1f, 0.55f, 1.45f},
        {-760.0f, 760.0f, -770.0f, -300.0f, 2600, 1.5f, 3.3f, 0.5f, 1.35f},
    };
    for (const Region& region : regions) {
        int placed = 0;
        for (int i = 0; i < region.target * 3 && placed < region.target; i++) {
            const float x = lerpf(region.x0, region.x1, rng());
            const float z = lerpf(region.z0, region.z1, rng());
            if (scatterBlocked(x, z)) continue;
            const float y = terrainHeight(x, z);
            if (y < WATER_LEVEL + 0.35f) continue;
            // Prefer open ground and vary the species mix with the same field noise
            // that drives the terrain shader.
            const float field = fbm2(nDetail, x * 0.022f, z * 0.022f, 3);
            const bool dry = rng() < 0.16f + std::max(0.0f, field) * 0.26f;
            Material* mat = dry ? m.grassCardDry : m.grassCardGreen;
            const float width = region.wMin + rng() * (region.wMax - region.wMin);
            const float height = region.hMin + rng() * (region.hMax - region.hMin);
            const Mat4 mtx = m4Mul(
                m4Translation(x, y + 0.012f, z),
                m4Mul(m4RotationY(rng() * TAU), m4Scaling(width, height, width)));
            builders.forMat(mat).add(geo, mtx);
            placed++;
        }
    }
    for (auto& kv : builders.list) {
        Material* mat = kv.first;
        MeshBuilder* builder = kv.second;
        Mesh* mesh = new Mesh(new Geometry(builder->build()), mat, "grass-" + mat->name, false, true, false, false);
        scene->add(mesh);
        delete builder;
    }
}

void buildScrub(Scene* scene, Materials& m) {
    Rng rng(4815u);
    MatBuilders builders;
    const Geometry geo = grassClumpGeometry(3);
    struct Region {
        float x0, x1, z0, z1;
        int target;
        float wMin, wMax, hMin, hMax;
    };
    const Region regions[2] = {
        {-320.0f, 320.0f, -260.0f, 360.0f, 850, 1.9f, 3.5f, 0.9f, 2.1f},
        {-900.0f, 900.0f, -830.0f, -260.0f, 600, 2.1f, 4.0f, 1.0f, 2.4f},
    };
    for (const Region& region : regions) {
        int placed = 0;
        for (int i = 0; i < region.target * 4 && placed < region.target; i++) {
            const float x = lerpf(region.x0, region.x1, rng());
            const float z = lerpf(region.z0, region.z1, rng());
            if (scatterBlocked(x, z)) continue;
            const float y = terrainHeight(x, z);
            if (y < WATER_LEVEL + 0.45f) continue;
            const float field = fbm2(nDetail, x * 0.019f, z * 0.019f, 3);
            const bool dry = rng() < 0.14f + std::max(0.0f, field) * 0.24f;
            Material* mat = dry ? m.bushCardDry : m.bushCardGreen;
            const float width = region.wMin + rng() * (region.wMax - region.wMin);
            const float height = region.hMin + rng() * (region.hMax - region.hMin);
            const Mat4 mtx = m4Mul(
                m4Translation(x, y + 0.015f, z),
                m4Mul(m4RotationY(rng() * TAU), m4Scaling(width, height, width)));
            builders.forMat(mat).add(geo, mtx);
            placed++;
        }
    }
    // A few weathered boulders give the grass something solid to break against.
    const Geometry sphereLo = sphereGeometry(1.0f, 9, 6);
    MeshBuilder& rockBuilder = builders.forMat(m.rockMat);
    int rocks = 0;
    for (int i = 0; i < 1400 && rocks < 180; i++) {
        const float x = (rng() * 2.0f - 1.0f) * 520.0f;
        const float z = -320.0f + rng() * 760.0f;
        if (scatterBlocked(x, z)) continue;
        const float y = terrainHeight(x, z);
        if (y < WATER_LEVEL + 0.2f) continue;
        const float rr = 0.16f + rng() * 0.62f;
        const float rot = rng() * TAU;
        const float sx = rr * (0.85f + rng() * 0.7f);
        const float sy = rr * (0.38f + rng() * 0.35f);
        const float sz = rr * (0.7f + rng() * 0.55f);
        const Mat4 mtx = m4Mul(
            m4Translation(x, y + rr * 0.32f, z),
            m4Mul(m4RotationY(rot), m4Scaling(sx, sy, sz)));
        rockBuilder.add(sphereLo, mtx);
        rocks++;
    }
    for (auto& kv : builders.list) {
        Material* mat = kv.first;
        MeshBuilder* builder = kv.second;
        Mesh* mesh = new Mesh(new Geometry(builder->build()), mat, "scrub-" + mat->name, false, true, false, false);
        scene->add(mesh);
        delete builder;
    }
}

// ---------------------------------------------------------------------------
// Scaled-space planet: a procedurally painted 600 km globe for high altitude.
// ---------------------------------------------------------------------------

struct C3 {
    float r, g, b;
};

C3 mixC(const C3& a, const C3& b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

void buildPlanetAssets(TextureAsset*& albedoOut, TextureAsset*& maskOut) {
    // The orbit scene shows the same Nerid globe as high-altitude flight, so
    // paint the 1024 x 512 atlas once and hand out the cached assets after.
    static TextureAsset* cachedAlbedo = nullptr;
    static TextureAsset* cachedMask = nullptr;
    if (cachedAlbedo && cachedMask) {
        albedoOut = cachedAlbedo;
        maskOut = cachedMask;
        return;
    }

    const int W = 1024, H = 512;
    std::vector<uint8_t> albedo(size_t(W) * size_t(H) * 4, 0);
    std::vector<uint8_t> mask(size_t(W) * size_t(H) * 4, 0);
    const Noise3D nLand = makeNoise3D(0x0e47a1u);
    const Noise3D nCoastP = makeNoise3D(0x7c2d19u);
    const Noise3D nBiome = makeNoise3D(0x13b4c7u);
    const Noise3D nDetailP = makeNoise3D(0x6ad9f3u);
    const Noise3D nCloud = makeNoise3D(0x39e0b5u);

    const C3 DEEP{4, 15, 33};
    const C3 MID{7, 32, 58};
    const C3 SHELF{22, 72, 88};
    const C3 GREEN_A{56, 80, 46};
    const C3 GREEN_B{104, 106, 64};
    const C3 DRY{130, 115, 78};
    const C3 ROCK{102, 94, 80};
    const C3 SNOW{205, 209, 214};
    const C3 ICE{214, 220, 224};

    for (int j = 0; j < H; j++) {
        const float v = (float(j) + 0.5f) / float(H);
        const float lat = (0.5f - v) * PI;
        const float cosLat = std::cos(lat);
        const float y = std::sin(lat);
        for (int i = 0; i < W; i++) {
            const float u = (float(i) + 0.5f) / float(W);
            const float lon = u * TAU;
            const float x = cosLat * std::cos(lon);
            const float z = cosLat * std::sin(lon);

            const float landField = fbm3(nLand, x * 1.55f + 3.7f, y * 1.55f - 1.3f, z * 1.55f + 2.9f, 4);
            const float landDetail = fbm3(nDetailP, x * 6.2f + 1.1f, y * 6.2f + 4.4f, z * 6.2f - 2.7f, 2);
            const float heightVal = landField + landDetail * 0.06f;

            // Put a bay and coastline under the launch meridian so the hand-off from
            // the local Meridian coast reads as a continuation rather than a cut.
            float du = std::abs(u - 0.25f);
            du = std::min(du, 1.0f - du);
            const float localW = std::exp(-(du * du) / (0.14f * 0.14f) - ((v - 0.5f) * (v - 0.5f)) / (0.12f * 0.12f));
            const float edge = fbm3(nCoastP, x * 6.4f + 4.8f, y * 6.4f - 3.6f, z * 6.4f + 2.2f, 2);
            const float coast = smoothstepf(-0.012f, 0.020f, (v - 0.473f) + edge * 0.022f + landDetail * 0.010f);
            const float globalLand = smoothstepf(0.045f, 0.070f, heightVal);
            const float land = clampf(globalLand + (coast - globalLand) * localW * 0.95f, 0.0f, 1.0f);

            C3 oceanCol = mixC(DEEP, MID, smoothstepf(-0.14f, 0.02f, heightVal));
            const float shelf = clampf(
                std::exp(-((v - 0.475f) * (v - 0.475f)) / (0.035f * 0.035f)) * localW * 0.6f
                    + smoothstepf(0.015f, 0.085f, heightVal) * 0.7f,
                0.0f, 1.0f);
            oceanCol = mixC(oceanCol, SHELF, shelf);

            const float biome = 0.5f + 0.5f * fbm3(nBiome, x * 2.4f + 5.3f, y * 2.4f - 1.2f, z * 2.4f + 3.7f, 2);
            const float grain = 0.5f + 0.5f * fbm3(nDetailP, x * 12.5f, y * 12.5f, z * 12.5f, 2);
            C3 landCol = mixC(GREEN_A, GREEN_B, smoothstepf(0.25f, 0.78f, biome));
            landCol = mixC(landCol, DRY, smoothstepf(0.55f, 0.90f, biome) * 0.5f);
            const float elevation = smoothstepf(0.02f, 0.30f, heightVal);
            landCol = mixC(landCol, ROCK, elevation * 0.55f);
            landCol = mixC(landCol, SNOW, smoothstepf(0.80f, 0.96f, elevation) * 0.55f);
            const float grainShade = 0.84f + 0.30f * grain;
            landCol.r *= grainShade;
            landCol.g *= grainShade;
            landCol.b *= grainShade;

            const float ice = smoothstepf(0.82f, 0.92f, std::abs(y) + edge * 0.035f);
            const float cloudBase = fbm3(nCloud, x * 2.05f + 6.7f, y * 2.05f + 1.3f, z * 2.05f - 3.4f, 4);
            const float cloudWisp = fbm3(nCloud, x * 7.3f - 4.1f, y * 7.3f +2.6f, z * 7.3f + 0.9f, 2);
            const float cloud = smoothstepf(0.032f, 0.21f, cloudBase + cloudWisp * 0.30f) * 0.84f;

            float r = oceanCol.r + (landCol.r - oceanCol.r) * land;
            float gch = oceanCol.g + (landCol.g - oceanCol.g) * land;
            float bch = oceanCol.b + (landCol.b - oceanCol.b) * land;
            r += (ICE.r - r) * ice;
            gch += (ICE.g - gch) * ice;
            bch += (ICE.b - bch) * ice;

            const size_t o = (size_t(j) * size_t(W) + size_t(i)) * 4;
            albedo[o] = uint8_t(clampf(std::round(r), 0.0f, 255.0f));
            albedo[o + 1] = uint8_t(clampf(std::round(gch), 0.0f, 255.0f));
            albedo[o + 2] = uint8_t(clampf(std::round(bch), 0.0f, 255.0f));
            albedo[o + 3] = 255;

            // Clouds are not baked into the albedo.
            const float oceanMask = (1.0f - land) * (1.0f - ice);
            mask[o] = uint8_t(clampf(std::round(oceanMask * 255.0f), 0.0f, 255.0f));
            mask[o + 1] = uint8_t(clampf(std::round(cloud * 255.0f), 0.0f, 255.0f));
            mask[o + 2] = uint8_t(clampf(std::round(ice * 255.0f), 0.0f, 255.0f));
            mask[o + 3] = 255;
        }
    }

    albedoOut = makeTextureAsset(W, H, std::move(albedo), true, true, "nerid-planet-albedo");
    maskOut = makeTextureAsset(W, H, std::move(mask), false, true, "nerid-planet-mask");
    cachedAlbedo = albedoOut;
    cachedMask = maskOut;
}

PlanetHandles buildPlanet(Scene* scene) {
    TextureAsset* albedo = nullptr;
    TextureAsset* mask = nullptr;
    buildPlanetAssets(albedo, mask);
    Node* root = new Node("planet-view");
    root->visible = false;

    Material* surfaceMat = material("nerid-planet")
        .shader("planet").color("#ffffff").roughness(0.8f).metallic(0.0f)
        .shadows(false, false).params(PLANET_RADIUS, 0.0f, 0.0f, 0.0f).baseColor(albedo).emissiveMap(mask).build();
    Mesh* surface = new Mesh(new Geometry(sphereGeometry(PLANET_RADIUS, 192, 96)), surfaceMat,
        "nerid-planet-surface", false, false, false, false);
    surface->position = {0.0f, -PLANET_RADIUS, 0.0f};
    // Turn the sphere so the texture's launch meridian sits on the world +Y
    // point above the pad, with textured north running toward -Z.
    surface->rotation = {-PI / 2.0f, 0.0f, 0.0f};
    root->add(surface);

    Material* atmosphereMat = material("nerid-atmosphere")
        .shader("atmosphere").color("#9dc8ff").transparent(true).opacity(1.0f)
        .shadows(false, false).build();
    Mesh* atmosphere = new Mesh(new Geometry(sphereGeometry(PLANET_RADIUS + PLANET_ATMOSPHERE, 128, 64)), atmosphereMat,
        "nerid-atmosphere-shell", false, false, false, false);
    atmosphere->position = {0.0f, -PLANET_RADIUS, 0.0f};
    atmosphere->rotation = {-PI / 2.0f, 0.0f, 0.0f};
    root->add(atmosphere);

    scene->add(root);
    PlanetHandles out;
    out.root = root;
    out.surface = surface;
    out.atmosphere = atmosphere;
    out.radius = PLANET_RADIUS;
    out.atmosphereTop = PLANET_ATMOSPHERE;
    return out;
}

// ---------------------------------------------------------------------------
// GPU particles: deluge steam on the pad and cold vapour venting from the rocket
// ---------------------------------------------------------------------------

FxSystem* buildFlightSmoke(Scene* scene) {
    const int padCount = 72;
    const int trailCount = 144;
    const int count = padCount + trailCount;
    FxSystem* system = new FxSystem();
    system->name = "flight-smoke";
    system->count = count;
    system->dynamic = true;
    system->padCount = padCount;
    system->instances.assign(size_t(count) * 18, 0.0f);
    std::vector<float>& inst = system->instances;
    for (int i = 0; i < count; i++) {
        const int o = i * 18;
        inst[o + 3] = 0.0f; inst[o + 4] = 0.0f; inst[o + 5] = 0.0f;
        inst[o + 6] = i < padCount ? 0.0f : float(i - padCount) / float(trailCount);
        inst[o + 7] = 1.0f;      // lifetime, rewritten by flight
        inst[o + 8] = 1.0f;      // size start
        inst[o + 9] = 2.0f;      // size end
        inst[o + 10] = 0.0f;     // opacity: hidden until launch
        inst[o + 11] = 0.0f;
        inst[o + 12] = std::fmod(float(i) * 0.61803398875f, 1.0f);
        inst[o + 13] = 1.0f;
        inst[o + 14] = 1.0f; inst[o + 15] = 0.97f; inst[o + 16] = 0.93f;
        inst[o + 17] = 0.0f;
        inst[o + 1] = -1000.0f;
    }
    scene->fx.push_back(system);
    return system;
}

void buildSteam(Scene* scene) {
    Rng rng(7331u);
    // Low, slow deluge steam drifting across the deck and launch table.
    const Vec3 mistVents[9] = {
        {-15.0f, 3.6f, 16.0f}, {13.0f, 3.6f, 15.0f}, {-9.0f, 3.4f, 23.0f},
        {10.0f, 3.4f, 22.0f}, {0.0f, 9.0f, 9.5f}, {-18.0f, 3.6f, -8.0f},
        {17.0f, 3.6f, -9.0f}, {-6.0f, 13.0f, 11.0f}, {6.0f, 13.0f, 11.0f},
    };
    const int mistCount = 18;
    FxSystem* mist = new FxSystem();
    mist->name = "deluge-steam";
    mist->count = mistCount;
    mist->instances.assign(size_t(mistCount) * 18, 0.0f);
    std::vector<float>& md = mist->instances;
    for (int i = 0; i < mistCount; i++) {
        const Vec3& v = mistVents[int(rng() * 9.0f) % 9];
        const int o = i * 18;
        md[o] = v.x + (rng() - 0.5f) * 2.0f;
        md[o + 1] = v.y + (rng() - 0.5f) * 1.0f;
        md[o + 2] = v.z + (rng() - 0.5f) * 2.0f;
        md[o + 3] = 0.8f + rng() * 1.1f;      // wind drift in X
        md[o + 4] = 0.35f + rng() * 0.65f;    // rise
        md[o + 5] = -0.35f + rng() * 0.5f;    // slight inward drift in Z
        md[o + 6] = rng();                    // phase
        md[o + 7] = 13.0f + rng() * 10.0f;    // lifetime
        md[o + 8] = 1.5f + rng() * 1.2f;      // start size
        md[o + 9] = 4.4f + rng() * 3.4f;      // end size
        md[o + 10] = 0.13f + rng() * 0.11f;   // opacity
        md[o + 11] = (rng() - 0.5f) * 0.12f;  // spin speed
        md[o + 12] = rng();                   // seed
        md[o + 13] = 0.82f + rng() * 0.35f;   // aspect
        md[o + 14] = 1.0f; md[o + 15] = 0.97f; md[o + 16] = 0.93f; // tint
        md[o + 17] = 0.5f + rng() * 0.75f;    // turbulence (m)
    }

    // Tight, bright cold-vapour pulses venting from the booster and core interstages.
    const Vec3 vapourVents[5] = {
        {7.0f, 22.0f, 1.8f}, {-7.0f, 25.5f, 1.6f}, {0.0f, 21.5f, 2.3f},
        {-2.1f, 34.5f, 2.2f}, {2.1f, 37.0f, 2.0f},
    };
    const int vapourCount = 12;
    FxSystem* vapour = new FxSystem();
    vapour->name = "cold-vapour";
    vapour->count = vapourCount;
    vapour->instances.assign(size_t(vapourCount) * 18, 0.0f);
    std::vector<float>& vd = vapour->instances;
    for (int i = 0; i < vapourCount; i++) {
        const Vec3& v = vapourVents[int(rng() * 5.0f) % 5];
        const int o = i * 18;
        vd[o] = v.x + (rng() - 0.5f) * 0.3f;
        vd[o + 1] = v.y + (rng() - 0.5f) * 0.5f;
        vd[o + 2] = v.z;
        vd[o + 3] = 0.35f + rng() * 0.55f;
        vd[o + 4] = 0.7f + rng() * 1.1f;
        vd[o + 5] = 0.05f + rng() * 0.25f;
        vd[o + 6] = rng();
        vd[o + 7] = 3.6f + rng() * 2.6f;
        vd[o + 8] = 0.32f + rng() * 0.3f;
        vd[o + 9] = 1.5f + rng() * 1.4f;
        vd[o + 10] = 0.38f + rng() * 0.2f;
        vd[o + 11] = (rng() - 0.5f) * 0.32f;
        vd[o + 12] = rng();
        vd[o + 13] = 0.72f + rng() * 0.28f;
        vd[o + 14] = 1.0f; vd[o + 15] = 0.985f; vd[o + 16] = 0.96f;
        vd[o + 17] = 0.12f + rng() * 0.22f;
    }

    scene->fx.clear();
    scene->fx.push_back(mist);
    scene->fx.push_back(vapour);
}

} // namespace

PlanetHandles buildNeridPlanet(Scene* scene, bool visible) {
    PlanetHandles planet = buildPlanet(scene);
    if (planet.root) planet.root->visible = visible;
    return planet;
}

const std::vector<CameraPreset>& cameraPresets() {
    static const std::vector<CameraPreset> presets = {
        {"hero", "Hero", "MERIDIAN LAUNCH COMPLEX · PAD 01", "Long Ascent 07", "PRE-LAUNCH · HOLD",
         "A 91-metre heavy-lift vehicle waits on Pad 01 in clear morning light above the Nerid coast.",
         {28.0f, 4.0f, 96.0f}, {-2.0f, 40.0f, 0.0f}, 58.0f, {0.012f, 0.0045f, 0.05f}},
        {"launch", "Launch", "ENGINE SECTION · LOW ANGLE", "Nine Engines", "FLAME TRENCH · CLEAR",
         "Five core engines and four booster engines hang above the flame trench, seconds from ignition.",
         {-46.0f, 1.5f, 80.0f}, {1.0f, 39.0f, 0.0f}, 52.0f, {0.011f, 0.005f, -0.055f}},
        {"tower", "Tower", "SERVICE STRUCTURE · 114 M", "Crew Access", "SWING ARMS · CONNECTED",
         "Umbilical lines, the crew access room and floodlight banks wrap around the vehicle.",
         {24.0f, 6.5f, 48.0f}, {-9.0f, 53.0f, -1.0f}, 56.0f, {0.01f, 0.006f, 0.07f}},
        {"complex", "Complex", "MERIDIAN BASE · COASTAL RANGE", "The Launch Complex", "PAD 01 · ACTIVE",
         "The hardstand, service tower, propellant farm, water tower and integration hall in morning light.",
         {-116.0f, 48.0f, 212.0f}, {2.0f, 30.0f, -15.0f}, 39.0f, {0.018f, 0.004f, -0.045f}},
        {"coast", "Coast", "NERID COAST · BAY 01", "The Nerid Coast", "OFFSHORE · CLEAR",
         "Tidal flats, offshore islands and open water beyond the pad, seen from the shoreline.",
         {260.0f, 22.0f, -360.0f}, {20.0f, 2.0f, -900.0f}, 48.0f, {0.014f, 0.004f, 0.05f}},
    };
    return presets;
}

MeridianWorld* buildMeridianScene() {
    Scene* scene = new Scene("Meridian Launch Complex");
    scene->sky.azimuth = 1.35f;
    scene->sky.elevation = 18.0f;
    scene->sky.sunColor = {1.0f, 0.92f, 0.82f};
    scene->sky.directIntensity = 8.6f;
    scene->sky.skyIntensity = 1.25f;
    scene->sky.mieScale = 0.55f;
    scene->sky.rayleighScale = 1.25f;
    scene->sky.mieG = 0.78f;
    scene->sky.sunAngularRadius = 0.0064f;
    scene->sky.sunDiskIntensity = 230.0f;
    scene->sky.sunDiskScale = 1.0f;
    scene->sky.cloudCoverage = 0.34f;
    scene->sky.cloudDensity = 0.9f;
    scene->sky.cloudAltitude = 2300.0f;
    scene->sky.cloudThickness = 1750.0f;
    // Offset the world-space cloud field so a bank sits across Pad 01's
    // ascent corridor: the rocket visibly enters and exits cloud on the way up.
    scene->sky.cloudOffset = {3939.0f, 1364.0f};
    scene->sky.cloudSpeed = 0.0035f;
    scene->sky.cloudScale = 1.65f;
    scene->sky.cloudDetail = 0.82f;
    scene->sky.cirrus = 0.46f;
    scene->sky.cloudBias = 0.0f;
    scene->sky.cloudSunTint = {1.0f, 0.88f, 0.76f};
    scene->sky.cloudShade = {0.17f, 0.21f, 0.31f};
    scene->sky.horizonHaze = 1.0f;

    scene->fog.density = 0.00022f;
    scene->fog.heightFalloff = 0.0018f;
    scene->fog.baseHeight = 0.0f;
    scene->fog.maxOpacity = 0.95f;
    scene->fog.sunScatter = 1.0f;
    scene->fog.color = {0.215f, 0.20f, 0.265f};

    scene->post.exposure = 0.82f;
    scene->post.bloomIntensity = 0.8f;
    scene->post.bloomThreshold = 1.0f;
    scene->post.bloomKnee = 0.55f;
    scene->post.saturation = 1.14f;
    scene->post.contrast = 0.25f;
    scene->post.vignette = 0.26f;
    scene->post.grain = 0.015f;
    scene->post.chromaticAberration = 0.00075f;
    scene->post.flare = 1.15f;
    scene->time = 0.0f;
    scene->camera.near = 0.25f;
    scene->camera.far = 45000.0f;
    const CameraPreset& hero = cameraPresets()[0];
    scene->camera.setPose(hero.position, hero.target, hero.fovY);

    Materials m = buildMaterials();
    m.grass->textures[TextureBaseColor] = groundDetailTexture();

    // --- Landscape and sea ------------------------------------------------
    Geometry* terrainGeo = new Geometry(buildTerrainGeometry());
    terrainGeo->bounds.min = {-6000.0f, -24.0f, -7400.0f};
    terrainGeo->bounds.max = {6000.0f, 260.0f, 5600.0f};
    terrainGeo->hasBounds = true;
    Mesh* terrain = new Mesh(terrainGeo, m.grass, "terrain", false, true, false, false);
    scene->add(terrain);

    scene->terrainMap = buildShoreHeightMap();
    scene->terrainMapTransform = {SHORE_X0, SHORE_Z0, 1.0f / SHORE_WIDTH, 1.0f / SHORE_DEPTH};
    scene->terrainMapRange = {SHORE_MIN_H, SHORE_MAX_H, WATER_LEVEL, 0.0f};

    Geometry* waterGeo = new Geometry(planeGeometry(160000.0f, 160000.0f, 1, 1));
    waterGeo->bounds.min = {-80000.0f, -0.1f, -110000.0f};
    waterGeo->bounds.max = {80000.0f, 0.1f, 50000.0f};
    waterGeo->hasBounds = true;
    Mesh* water = new Mesh(waterGeo, m.water, "nerid-sea", false, false, false, false);
    water->position = {0.0f, WATER_LEVEL, -30000.0f};
    scene->add(water);

    // --- Launch complex ----------------------------------------------------
    const float padR = buildPadSurface(scene, m);
    addDeckRailings(scene, m, padR);
    buildSitePaving(scene, m);
    buildScrub(scene, m);
    buildGroundCover(scene, m);
    RocketHandles rocket = buildRocket(scene, m);
    buildTower(scene, m);
    buildLaunchTable(scene, m);
    buildHangar(scene, m);
    buildTankFarm(scene, m);
    buildWaterTower(scene, m);
    buildLightningProtection(scene, m);

    // Pad and apron graphics.
    FitOpts padNumOpts;
    padNumOpts.width = 768; padNumOpts.height = 512; padNumOpts.fill = "#e4b02b";
    padNumOpts.fitW = 0.84f; padNumOpts.fitH = 0.82f; padNumOpts.tracking = 6.0f;
    TextureAsset* padNumberAsset = fittedText("01", padNumOpts);
    Material* padNumber = decalMaterial(padNumberAsset, "pad-number", "#ffffff", 0.55f, 0.1f);
    addDecal(scene, "pad-number", groundDecalGeometry({0.0f, PAD_TOP + 0.026f, 24.0f}, 9.0f, 6.0f, 0.0f), padNumber);
    Material* stopBarMat = material("pad-marking").roughness(0.55f).shader("pbr").color("#e4b02b").clearcoat(0.1f).build();
    PartMap markPm;
    // Guide lines from the stairs toward the launch table.
    for (float sx : {-2.7f, 2.7f}) {
        markPm.get(stopBarMat).addBox(0.28f, 0.015f, 6.2f, m4Translation(sx, PAD_TOP + 0.02f, 30.1f));
    }
    markPm.get(stopBarMat).addBox(5.68f, 0.015f, 0.28f, m4Translation(0.0f, PAD_TOP + 0.02f, 33.2f));
    markPm.finish(scene, {0.0f, 0.0f, 0.0f}, "pad-marks-");

    // Tower sign and small technical plaques.
    LightSignOptions padSignOpts;
    padSignOpts.width = 512; padSignOpts.height = 192; padSignOpts.fill = "#ffb45f"; padSignOpts.tracking = 6.0f;
    TextureAsset* padSign = lightSignTexture("PAD 01", padSignOpts);
    scene->add(worldSign(padSign, {-23.0f, 20.8f, 8.36f}, {3.5f, 0.0f, 0.0f}, {0.0f, 1.32f, 0.0f}, 2.4f, "tower-pad-sign"));
    PartMap signFrame;
    signFrame.get(m.towerDark).addBox(3.9f, 1.65f, 0.24f, m4Translation(-23.0f, 20.8f, 8.18f));
    signFrame.get(m.towerSteel).addBeam({-24.7f, 21.6f, 8.2f}, {-24.7f, 24.0f, 7.0f}, 0.15f, 0.15f);
    signFrame.get(m.towerSteel).addBeam({-21.3f, 21.6f, 8.2f}, {-21.3f, 24.0f, 7.0f}, 0.15f, 0.15f);
    signFrame.finish(scene, {0.0f, 0.0f, 0.0f}, "tower-sign-frame-");

    // Floodlights around the complex and local fill lights.
    buildFloodlight(scene, m, -68.0f, 34.0f, std::atan2(68.0f, -34.0f), 27.5f);
    buildFloodlight(scene, m, 72.0f, 35.0f, std::atan2(-72.0f, -35.0f), 27.5f);
    scene->addPointLight(PointLight{"flood-left", {-17.5f, 24.0f, 25.0f}, colorHex("#ffc58b"), 3100.0f, 78.0f});
    scene->addPointLight(PointLight{"flood-right", {23.0f, 24.0f, 26.0f}, colorHex("#ffd2a2"), 2500.0f, 78.0f});
    scene->addPointLight(PointLight{"tower-bank", {-14.0f, 58.0f, 12.0f}, colorHex("#ffd3a6"), 1900.0f, 62.0f});
    scene->addPointLight(PointLight{"pad-bounce", {6.0f, 12.0f, 32.0f}, colorHex("#ffb878"), 900.0f, 52.0f});

    buildGroundSupport(scene, m);
    buildSteam(scene);
    FxSystem* smoke = buildFlightSmoke(scene);

    // Distant navigation beacon on a small offshore buoy (scale cue on the horizon).
    PartMap buoyPm;
    buoyPm.get(m.towerSteel).addCylinder(1.1f, 0.8f, 3.2f, 16, m4Translation(0.0f, 1.6f, 0.0f));
    buoyPm.get(m.lampWarm).addSphere(0.5f, 14, 10, m4Translation(0.0f, 3.7f, 0.0f));
    buoyPm.finish(scene, {320.0f, WATER_LEVEL, -760.0f}, "buoy-");

    // Bundle all local set dressing and scenery. The flight hands this group off
    // to the scaled-space planet once the rocket clears the local terrain.
    Node* environmentRoot = new Node("meridian-environment");
    const std::vector<Node*> snapshot = scene->root.children;
    for (Node* node : snapshot) {
        if (node != rocket.root) environmentRoot->add(node);
    }
    scene->root.add(environmentRoot);
    PlanetHandles planet = buildPlanet(scene);

    scene->shadowBounds.min = {-66.0f, 0.0f, -70.0f};
    scene->shadowBounds.max = {66.0f, 117.0f, 66.0f};
    scene->hasShadowBounds = true;

    MeridianWorld* world = new MeridianWorld();
    world->scene = scene;
    world->rocket = rocket;
    world->environmentRoot = environmentRoot;
    world->planet = planet;
    world->smoke = smoke;

    // Mirrors the JS scene.userData handles for any consumer that reads them directly.
    scene->userData["presets"] = const_cast<std::vector<CameraPreset>*>(&cameraPresets());
    scene->userData["rocket"] = &world->rocket;
    scene->userData["environmentRoot"] = environmentRoot;
    scene->userData["planet"] = &world->planet;
    return world;
}

} // namespace longascent
