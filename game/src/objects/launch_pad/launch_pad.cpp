// Long Ascent — Meridian launch pad, apron, site paving and launch table.
#include "game/objects/launch_pad/launch_pad.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "game/common/part_map.hpp"
#include "game/core/world_constants.hpp"
#include "game/objects/terrain/terrain.hpp"
#include "game/scenes/meridian/materials/materials.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"
#include "scenes/meridian/common.hpp"
#include "scenes/meridian/textures/textures.hpp"

namespace game {

using namespace pookoo;
using namespace meridian;

namespace {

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

float buildPadSurface(Node* parent, MeridianMaterials& m) {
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
    parent->add(topMesh);
    Mesh* wallMesh = new Mesh(new Geometry(finalizePlain(std::move(walls))), m.padWalls, "pad-walls", true, true, false, false);
    parent->add(wallMesh);

    // Apron disc under the pad.
    Mesh* apron = new Mesh(new Geometry(finalizePlain(discGeometry(52.0f, 128))), m.apron, "apron", false, true, false, false);
    apron->position = {0.0f, 0.012f, 0.0f};
    parent->add(apron);

    // Service road with dashed centre line.
    Mesh* road = new Mesh(new Geometry(finalizePlain(roadGeometry(43.0f, 300.0f, 8.2f, 3.0f))), m.road, "service-road", false, true, false, false);
    road->position = {0.0f, 0.03f, 0.0f};
    parent->add(road);

    PartMap pm;
    for (float z = 50.0f; z < 295.0f; z += 8.5f) {
        const float x = roadCenterX(z), x2 = roadCenterX(z + 2.6f);
        const float mx = (x + x2) / 2.0f, mz = z + 1.3f;
        const Vec3 dir = v3Normalize({x2 - x, 0.0f, 2.6f});
        const float yaw = std::atan2(dir.x, dir.z);
        pm.get(m.hazardYellow).addBox(0.16f, 0.01f, 2.4f, m4Mul(m4Translation(mx, 0.047f, mz), m4RotationY(yaw)));
    }
    pm.finish(parent, {0.0f, 0.0f, 0.0f}, "road-");

    // Pad access stairs on the south flat.
    PartMap stairPm;
    const float stairW = 10.4f, run = 0.5f, rise = 0.2f;
    const int steps = 15;
    for (int i = 0; i < steps; i++) {
        const float z = 33.35f + float(steps - 1 - i) * run + run / 2.0f;
        const float topY = float(i + 1) * rise;
        stairPm.get(m.apron).addBox(stairW, topY, run, m4Translation(0.0f, topY / 2.0f, z));
    }
    stairPm.finish(parent, {0.0f, 0.0f, 0.0f}, "stairs-");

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
    railPm.finish(parent, {0.0f, 0.0f, 0.0f}, "stair-rails-");
    return R_OUT;
}

void addDeckRailings(Node* parent, MeridianMaterials& m, float R_OUT) {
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
    pm.finish(parent, {0.0f, 0.0f, 0.0f}, "deck-rail-");
}

void buildLaunchTable(Node* parent, MeridianMaterials& m) {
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

    pm.finish(parent, {0.0f, 0.0f, 0.0f}, "table-");
}

void buildSitePaving(Node* parent, MeridianMaterials& m) {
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
    pm.finish(parent, {0.0f, 0.0f, 0.0f}, "paving-");
}

void buildPadGraphics(Node* parent, MeridianMaterials& m) {
    // Pad and apron graphics.
    FitOpts padNumOpts;
    padNumOpts.width = 768; padNumOpts.height = 512; padNumOpts.fill = "#e4b02b";
    padNumOpts.fitW = 0.84f; padNumOpts.fitH = 0.82f; padNumOpts.tracking = 6.0f;
    TextureAsset* padNumberAsset = fittedText("01", padNumOpts);
    Material* padNumber = decalMaterial(padNumberAsset, "pad-number", "#ffffff", 0.55f, 0.1f);
    addDecal(parent, "pad-number", groundDecalGeometry({0.0f, PAD_TOP + 0.026f, 24.0f}, 9.0f, 6.0f, 0.0f), padNumber);
    Material* stopBarMat = material("pad-marking").roughness(0.55f).shader("pbr").color("#e4b02b").clearcoat(0.1f).build();
    PartMap markPm;
    // Guide lines from the stairs toward the launch table.
    for (float sx : {-2.7f, 2.7f}) {
        markPm.get(stopBarMat).addBox(0.28f, 0.015f, 6.2f, m4Translation(sx, PAD_TOP + 0.02f, 30.1f));
    }
    markPm.get(stopBarMat).addBox(5.68f, 0.015f, 0.28f, m4Translation(0.0f, PAD_TOP + 0.02f, 33.2f));
    markPm.finish(parent, {0.0f, 0.0f, 0.0f}, "pad-marks-");
}

void buildBuoy(Node* parent, MeridianMaterials& m) {
    // Distant navigation beacon on a small offshore buoy (scale cue on the horizon).
    PartMap buoyPm;
    buoyPm.get(m.towerSteel).addCylinder(1.1f, 0.8f, 3.2f, 16, m4Translation(0.0f, 1.6f, 0.0f));
    buoyPm.get(m.lampWarm).addSphere(0.5f, 14, 10, m4Translation(0.0f, 3.7f, 0.0f));
    buoyPm.finish(parent, {320.0f, WATER_LEVEL, -760.0f}, "buoy-");
}

} // namespace

LaunchPad::LaunchPad(MeridianMaterials& m) : Object("launch-pad") {
    const float padR = buildPadSurface(this, m);
    addDeckRailings(this, m, padR);
    buildSitePaving(this, m);
    buildLaunchTable(this, m);
    buildPadGraphics(this, m);
    buildBuoy(this, m);
}

} // namespace game
