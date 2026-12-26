// Long Ascent — scaled-space Nerid planet proxy shared by Meridian flight and Orbit.
#include "game/objects/nerid_planet/nerid_planet.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "game/core/world_constants.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"

namespace game {

using namespace pookoo;

namespace {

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

} // namespace

NeridPlanet::NeridPlanet(bool visible, bool procedural) : Object("planet-view") {
    this->visible = visible;

    Material* surfaceMat = nullptr;
    if (procedural) {
        TextureAsset* albedo = nullptr;
        TextureAsset* mask = nullptr;
        buildPlanetAssets(albedo, mask);
        surfaceMat = material("nerid-planet")
            .shader("planet").color("#ffffff").roughness(0.8f).metallic(0.0f)
            .shadows(false, false).params(PLANET_RADIUS, 0.0f, 0.0f, 0.0f)
            .baseColor(albedo).emissiveMap(mask).build();
    } else {
        // The caller supplies its own globe material (Orbit's Earth maps); the
        // neutral fallback matches the old procedurally-painted planet colour.
        surfaceMat = material("nerid-planet-neutral")
            .shader("planet").colorVec({0.68f, 0.72f, 0.78f}).roughness(0.8f).metallic(0.0f)
            .shadows(false, false).params(PLANET_RADIUS, 0.0f, 0.0f, 0.0f).build();
    }

    Mesh* surface = new Mesh(new Geometry(sphereGeometry(PLANET_RADIUS, 192, 96)), surfaceMat,
        "nerid-planet-surface", false, false, false, false);
    surface->position = {0.0f, -PLANET_RADIUS, 0.0f};
    // Turn the sphere so the texture's launch meridian sits on the world +Y
    // point above the pad, with textured north running toward -Z.
    surface->rotation = {-PI / 2.0f, 0.0f, 0.0f};
    add(surface);
    surface_ = surface;

    Material* atmosphereMat = material("nerid-atmosphere")
        .shader("atmosphere").color("#9dc8ff").transparent(true).opacity(1.0f)
        .shadows(false, false).build();
    // The additive shell is deliberately drawn from its inside (the far
    // hemisphere). With back-face culling that leaves only the halo outside
    // the planet's silhouette instead of a glow washing over the continents.
    Mesh* atmosphere = new Mesh(new Geometry(invertGeometry(sphereGeometry(PLANET_RADIUS + PLANET_ATMOSPHERE, 128, 64))), atmosphereMat,
        "nerid-atmosphere-shell", false, false, false, false);
    atmosphere->position = {0.0f, -PLANET_RADIUS, 0.0f};
    atmosphere->rotation = {-PI / 2.0f, 0.0f, 0.0f};
    add(atmosphere);
    atmosphere_ = atmosphere;
}

void NeridPlanet::setSurfaceMaterial(Material* material, bool satelliteMaps) noexcept {
    if (surface_) surface_->material = material;
    usesSatelliteMaps_ = satelliteMaps;
}

} // namespace game
