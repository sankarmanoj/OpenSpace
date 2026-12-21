// Long Ascent — Meridian coastal grass, scrub and rock scatter.
#include "game/objects/vegetation/vegetation.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "game/core/world_constants.hpp"
#include "game/objects/terrain/terrain.hpp"
#include "game/scenes/meridian/materials/materials.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"
#include "scenes/meridian/presets.hpp"

namespace game {

using namespace pookoo;
using namespace meridian;

namespace {

// Same field noise that drives the terrain shader; drives the species mix.
const Noise2D nDetail = makeNoise2D(67);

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

void buildGroundCover(Node* parent, MeridianMaterials& m) {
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
        parent->add(mesh);
        delete builder;
    }
}

void buildScrub(Node* parent, MeridianMaterials& m) {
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
        parent->add(mesh);
        delete builder;
    }
}

} // namespace

Vegetation::Vegetation(MeridianMaterials& m) : Object("vegetation") {
    buildScrub(this, m);
    buildGroundCover(this, m);
}

} // namespace game
