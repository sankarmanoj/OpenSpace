// Long Ascent — Meridian terrain heightfield, terrain/sea meshes and shore map.
#include "game/objects/terrain/terrain.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

#include "game/core/world_constants.hpp"
#include "game/scenes/meridian/materials/materials.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"

namespace game {

using namespace pookoo;

namespace {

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

} // namespace

Terrain::Terrain(MeridianMaterials& m) : Object("meridian-terrain") {
    Geometry* terrainGeo = new Geometry(buildTerrainGeometry());
    terrainGeo->bounds.min = {-6000.0f, -24.0f, -7400.0f};
    terrainGeo->bounds.max = {6000.0f, 260.0f, 5600.0f};
    terrainGeo->hasBounds = true;
    Mesh* terrain = new Mesh(terrainGeo, m.grass, "terrain", false, true, false, false);
    add(terrain);

    shoreMap_ = buildShoreHeightMap();

    Geometry* waterGeo = new Geometry(planeGeometry(160000.0f, 160000.0f, 1, 1));
    waterGeo->bounds.min = {-80000.0f, -0.1f, -110000.0f};
    waterGeo->bounds.max = {80000.0f, 0.1f, 50000.0f};
    waterGeo->hasBounds = true;
    Mesh* water = new Mesh(waterGeo, m.water, "nerid-sea", false, false, false, false);
    water->position = {0.0f, WATER_LEVEL, -30000.0f};
    add(water);
}

Vec4 Terrain::shoreMapTransform() noexcept {
    return {SHORE_X0, SHORE_Z0, 1.0f / SHORE_WIDTH, 1.0f / SHORE_DEPTH};
}

Vec4 Terrain::shoreMapRange() noexcept {
    return {SHORE_MIN_H, SHORE_MAX_H, WATER_LEVEL, 0.0f};
}

} // namespace game
