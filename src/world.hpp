#pragma once

#include "math.hpp"
#include "ocean.hpp"

#include <cstring>
#include <cstdio>
#include <vector>

namespace aether {

// ---------------------------------------------------------------------------
// Timeline (seconds, loops seamlessly)
// ---------------------------------------------------------------------------
constexpr float T_LOOP = 72.0f;
constexpr float T_DRIFT_END = 7.0f;
constexpr float T_RING_END = 22.0f;
constexpr float T_GATE_END = 28.0f;   // warp A begins / gate aperture crossed
constexpr float T_WARP_A_END = 36.0f; // emerge above Nyx
constexpr float T_NYX_END = 62.0f;    // warp B begins / portal crossed
constexpr float T_WARP_B_END = 72.0f; // loops back to t = 0

inline const Vec3 B_BASE{20000.0f, 0.0f, 20000.0f};

inline const Vec3 A_PLANET_CENTER{-700.0f, -800.0f, -3000.0f};
constexpr float A_PLANET_RADIUS = 1050.0f;
constexpr float A_RING_INNER = 1550.0f;
constexpr float A_RING_OUTER = 3050.0f;

inline const Vec3 A_SUN_DIR = normalize(Vec3{0.71f, 0.28f, -0.62f});
inline const Vec3 B_SUN_DIR = normalize(Vec3{-0.46f, 0.105f, -0.88f});

inline const Vec3 MOON_B_LOCAL{1750.0f, 1450.0f, -5600.0f};
constexpr float MOON_B_RADIUS = 1120.0f;
constexpr float RING_B_OUTER = 2600.0f;
inline const Vec3 MOON_B_CENTER = B_BASE + MOON_B_LOCAL;
inline const Vec3 PORTAL_B_LOCAL{0.0f, 360.0f, -1400.0f};
inline const Vec3 PORTAL_B_CENTER = B_BASE + PORTAL_B_LOCAL;

constexpr int ACT_COUNT = 6;

struct Vertex {
    float pos[3];
    float nrm[3];
    float uv[2];
    float col[4];
};
static_assert(sizeof(Vertex) == 48, "Vertex layout must stay tightly packed");

struct Instance {
    float model[16];
    float color[4];
    float params[4];
};
static_assert(sizeof(Instance) == 96, "Instance layout must stay tightly packed");

struct Mesh {
    std::vector<Vertex> v;
};

struct Hue {
    float r, g, b;
};

inline const Hue HUES_A[5] = {
    {0.12f, 0.74f, 1.00f}, {0.50f, 0.32f, 1.00f}, {1.00f, 0.22f, 0.62f},
    {0.30f, 1.00f, 0.83f}, {1.00f, 0.64f, 0.28f},
};
inline const Hue HUES_B[5] = {
    {0.06f, 0.78f, 1.00f}, {0.18f, 1.00f, 0.62f}, {0.48f, 0.22f, 0.98f},
    {1.00f, 0.16f, 0.55f}, {1.00f, 0.56f, 0.16f},
};

inline Vertex mkVert(const Vec3& p, const Vec3& n, const Vec2& uv, const Vec4& c) {
    Vertex v;
    v.pos[0] = p.x; v.pos[1] = p.y; v.pos[2] = p.z;
    v.nrm[0] = n.x; v.nrm[1] = n.y; v.nrm[2] = n.z;
    v.uv[0] = uv.x; v.uv[1] = uv.y;
    v.col[0] = c.x; v.col[1] = c.y; v.col[2] = c.z; v.col[3] = c.w;
    return v;
}

inline void pushTri(Mesh& m, const Vec3& a, const Vec3& b, const Vec3& c,
                    const Vec2& ua, const Vec2& ub, const Vec2& uc, const Vec4& col) {
    Vec3 n = normalize(cross(b - a, c - a));
    m.v.push_back(mkVert(a, n, ua, col));
    m.v.push_back(mkVert(b, n, ub, col));
    m.v.push_back(mkVert(c, n, uc, col));
}

inline void pushQuad(Mesh& m, const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
                     const Vec2& ua, const Vec2& ub, const Vec2& uc, const Vec2& ud, const Vec4& col) {
    pushTri(m, a, b, c, ua, ub, uc, col);
    pushTri(m, a, c, d, ua, uc, ud, col);
}

inline Instance mkInstance(const Mat4& model, const Vec4& color, const Vec4& params) {
    Instance inst;
    std::memcpy(inst.model, model.m, sizeof(inst.model));
    inst.color[0] = color.x; inst.color[1] = color.y; inst.color[2] = color.z; inst.color[3] = color.w;
    inst.params[0] = params.x; inst.params[1] = params.y; inst.params[2] = params.z; inst.params[3] = params.w;
    return inst;
}

inline float distPointSegment(const Vec3& p, const Vec3& a, const Vec3& b) {
    Vec3 ab = b - a;
    float denom = dot(ab, ab);
    float t = denom > 1e-12f ? clampf(dot(p - a, ab) / denom, 0.0f, 1.0f) : 0.0f;
    return length(p - (a + ab * t));
}

// ---------------------------------------------------------------------------
// Procedural geometry builders
// ---------------------------------------------------------------------------

inline Mesh makeSphere(int rings, int sectors) {
    Mesh m;
    for (int lat = 0; lat < rings; ++lat) {
        float v0 = static_cast<float>(lat) / rings;
        float v1 = static_cast<float>(lat + 1) / rings;
        float phi0 = (v0 - 0.5f) * PI;
        float phi1 = (v1 - 0.5f) * PI;
        for (int lon = 0; lon < sectors; ++lon) {
            float u0 = static_cast<float>(lon) / sectors;
            float u1 = static_cast<float>(lon + 1) / sectors;
            float th0 = u0 * TAU, th1 = u1 * TAU;
            auto P = [&](float phi, float th) {
                float cp = std::cos(phi);
                return Vec3{cp * std::cos(th), std::sin(phi), cp * std::sin(th)};
            };
            Vec3 p00 = P(phi0, th0), p10 = P(phi1, th0), p01 = P(phi0, th1), p11 = P(phi1, th1);
            Vec2 ua{u0, v0}, ub{u0, v1}, uc{u1, v0}, ud{u1, v1};
            Vec4 col{1, 1, 1, 1};
            m.v.push_back(mkVert(p00, p00, ua, col));
            m.v.push_back(mkVert(p10, p10, ub, col));
            m.v.push_back(mkVert(p11, p11, ud, col));
            m.v.push_back(mkVert(p00, p00, ua, col));
            m.v.push_back(mkVert(p11, p11, ud, col));
            m.v.push_back(mkVert(p01, p01, uc, col));
        }
    }
    return m;
}

inline Mesh makeRingMesh(int radialSegs, int angularSegs) {
    Mesh m;
    Vec4 col{1, 1, 1, 1};
    for (int i = 0; i < radialSegs; ++i) {
        float r0 = lerpf(0.5f, 1.0f, static_cast<float>(i) / radialSegs);
        float r1 = lerpf(0.5f, 1.0f, static_cast<float>(i + 1) / radialSegs);
        float u0 = static_cast<float>(i) / radialSegs;
        float u1 = static_cast<float>(i + 1) / radialSegs;
        for (int j = 0; j < angularSegs; ++j) {
            float a0 = static_cast<float>(j) / angularSegs * TAU;
            float a1 = static_cast<float>(j + 1) / angularSegs * TAU;
            Vec2 uv00{u0, static_cast<float>(j) / angularSegs};
            Vec2 uv01{u0, static_cast<float>(j + 1) / angularSegs};
            Vec2 uv10{u1, static_cast<float>(j) / angularSegs};
            Vec2 uv11{u1, static_cast<float>(j + 1) / angularSegs};
            Vec3 p00{r0 * std::cos(a0), 0.0f, r0 * std::sin(a0)};
            Vec3 p01{r0 * std::cos(a1), 0.0f, r0 * std::sin(a1)};
            Vec3 p10{r1 * std::cos(a0), 0.0f, r1 * std::sin(a0)};
            Vec3 p11{r1 * std::cos(a1), 0.0f, r1 * std::sin(a1)};
            Vec3 n{0, 1, 0};
            m.v.push_back(mkVert(p00, n, uv00, col));
            m.v.push_back(mkVert(p10, n, uv10, col));
            m.v.push_back(mkVert(p11, n, uv11, col));
            m.v.push_back(mkVert(p00, n, uv00, col));
            m.v.push_back(mkVert(p11, n, uv11, col));
            m.v.push_back(mkVert(p01, n, uv01, col));
        }
    }
    return m;
}

inline Mesh makeOceanMesh(int segs, float halfSize) {
    Mesh m;
    Vec4 col{1, 1, 1, 1};
    for (int iz = 0; iz < segs; ++iz) {
        for (int ix = 0; ix < segs; ++ix) {
            float x0 = lerpf(-halfSize, halfSize, static_cast<float>(ix) / segs);
            float x1 = lerpf(-halfSize, halfSize, static_cast<float>(ix + 1) / segs);
            float z0 = lerpf(-halfSize, halfSize, static_cast<float>(iz) / segs);
            float z1 = lerpf(-halfSize, halfSize, static_cast<float>(iz + 1) / segs);
            Vec3 p00{x0, 0, z0}, p10{x1, 0, z0}, p01{x0, 0, z1}, p11{x1, 0, z1};
            Vec3 n{0, 1, 0};
            Vec2 u00{x0, z0}, u10{x1, z0}, u01{x0, z1}, u11{x1, z1};
            m.v.push_back(mkVert(p00, n, u00, col));
            m.v.push_back(mkVert(p11, n, u11, col));
            m.v.push_back(mkVert(p10, n, u10, col));
            m.v.push_back(mkVert(p00, n, u00, col));
            m.v.push_back(mkVert(p01, n, u01, col));
            m.v.push_back(mkVert(p11, n, u11, col));
        }
    }
    return m;
}

inline Mesh makeCrystalMesh() {
    Mesh m;
    const int S = 6;
    const Vec4 col{1, 1, 1, 1};
    Vec3 tipBottom{0.0f, -1.30f, 0.0f};
    Vec3 tipTop{0.0f, 1.70f, 0.0f};
    Vec3 ring1[S], ring2[S];
    for (int i = 0; i < S; ++i) {
        float a1 = static_cast<float>(i) / S * TAU;
        float a2 = a1 + PI / 6.0f;
        float wob = 0.88f + 0.24f * hashF(static_cast<uint32_t>(i) * 13u + 7u);
        ring1[i] = {std::cos(a1) * 0.68f * wob, -0.42f, std::sin(a1) * 0.68f * wob};
        ring2[i] = {std::cos(a2) * 0.95f * (0.88f + 0.24f * hashF(static_cast<uint32_t>(i) * 31u + 3u)),
                    0.56f + 0.10f * hashF(static_cast<uint32_t>(i) * 7u + 5u),
                    std::sin(a2) * 0.95f};
    }
    for (int i = 0; i < S; ++i) {
        int j = (i + 1) % S;
        pushTri(m, tipBottom, ring1[j], ring1[i], {0.5f, 0.0f}, {1.0f, 0.3f}, {0.0f, 0.3f}, col);
        pushTri(m, ring1[i], ring1[j], ring2[i], {0.0f, 0.3f}, {1.0f, 0.3f}, {0.2f, 0.65f}, col);
        pushTri(m, ring1[j], ring2[j], ring2[i], {1.0f, 0.3f}, {0.8f, 0.65f}, {0.2f, 0.65f}, col);
        pushTri(m, ring2[i], ring2[j], tipTop, {0.0f, 0.65f}, {1.0f, 0.65f}, {0.5f, 1.0f}, col);
    }
    return m;
}

inline void addIcoRock(Mesh& m, uint32_t seed, int subdiv) {
    const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
    static const float baseVerts[12][3] = {
        {-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0},
        {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t},
        {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1},
    };
    static const int baseFaces[20][3] = {
        {0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11},
        {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
        {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9},
        {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1},
    };
    Vec3 v[12];
    for (int i = 0; i < 12; ++i) v[i] = normalize(Vec3{baseVerts[i][0], baseVerts[i][1], baseVerts[i][2]});

    Rng rng(seed);
    Vec3 stretch{rng.range(0.8f, 1.15f), rng.range(0.68f, 1.05f), rng.range(0.8f, 1.15f)};
    Vec3 noiseOff{rng.range(-20.0f, 20.0f), rng.range(-20.0f, 20.0f), rng.range(-20.0f, 20.0f)};
    float ridgeAmp = rng.range(0.32f, 0.62f);
    Vec4 col{0, 0, 0, 1};

    auto surface = [&](Vec3 dir) {
        float n1 = fbmCPU(dir * 1.55f + noiseOff, 4) - 0.5f;
        float n2 = valueNoise3(dir * 5.2f + noiseOff * 1.7f) - 0.5f;
        float ridge = 1.0f - std::fabs(fbmCPU(dir * 2.7f + noiseOff * 0.5f, 3) * 2.0f - 1.0f);
        float radius = 1.0f + ridgeAmp * n1 * 1.35f + 0.20f * n2 + 0.20f * (ridge - 0.55f);
        radius = clampf(radius, 0.55f, 1.65f);
        Vec3 q = dir * radius;
        q.x *= stretch.x; q.y *= stretch.y; q.z *= stretch.z;
        return q;
    };

    const float inv = 1.0f / static_cast<float>(subdiv);
    for (int f = 0; f < 20; ++f) {
        Vec3 A = v[baseFaces[f][0]], B = v[baseFaces[f][1]], C = v[baseFaces[f][2]];
        for (int i = 0; i < subdiv; ++i) {
            for (int j = 0; j < subdiv - i; ++j) {
                auto bary = [&](int ii, int jj) {
                    Vec3 dir = normalize(A + (B - A) * (static_cast<float>(ii) * inv) +
                                         (C - A) * (static_cast<float>(jj) * inv));
                    return surface(dir);
                };
                Vec3 p00 = bary(i, j), p10 = bary(i + 1, j), p01 = bary(i, j + 1);
                pushTri(m, p00, p10, p01, {0, 0}, {1, 0}, {0, 1}, col);
                if (i + j + 2 <= subdiv) {
                    Vec3 p11 = bary(i + 1, j + 1);
                    pushTri(m, p10, p11, p01, {1, 0}, {1, 1}, {0, 1}, col);
                }
            }
        }
    }
}

inline Mesh makeRockMesh(uint32_t seed, int subdiv) {
    Mesh m;
    addIcoRock(m, seed, subdiv);
    return m;
}

inline void addTorus(Mesh& m, float R, float r, int segMajor, int segMinor, float zOffset, const Vec4& col) {
    auto P = [&](float u, float v) {
        float cu = std::cos(u), su = std::sin(u);
        float cv = std::cos(v), sv = std::sin(v);
        return Vec3{(R + r * cv) * cu, (R + r * cv) * su, r * sv + zOffset};
    };
    auto N = [&](float u, float v) {
        float cu = std::cos(u), su = std::sin(u);
        float cv = std::cos(v), sv = std::sin(v);
        return Vec3{cv * cu, cv * su, sv};
    };
    for (int i = 0; i < segMajor; ++i) {
        float u0 = static_cast<float>(i) / segMajor * TAU;
        float u1 = static_cast<float>(i + 1) / segMajor * TAU;
        for (int j = 0; j < segMinor; ++j) {
            float v0 = static_cast<float>(j) / segMinor * TAU;
            float v1 = static_cast<float>(j + 1) / segMinor * TAU;
            Vec3 p00 = P(u0, v0), p10 = P(u1, v0), p01 = P(u0, v1), p11 = P(u1, v1);
            Vec3 n00 = N(u0, v0), n10 = N(u1, v0), n01 = N(u0, v1), n11 = N(u1, v1);
            Vec2 t00{static_cast<float>(i) / segMajor, static_cast<float>(j) / segMinor};
            Vec2 t10{static_cast<float>(i + 1) / segMajor, static_cast<float>(j) / segMinor};
            Vec2 t01{static_cast<float>(i) / segMajor, static_cast<float>(j + 1) / segMinor};
            Vec2 t11{static_cast<float>(i + 1) / segMajor, static_cast<float>(j + 1) / segMinor};
            m.v.push_back(mkVert(p00, n00, t00, col));
            m.v.push_back(mkVert(p10, n10, t10, col));
            m.v.push_back(mkVert(p11, n11, t11, col));
            m.v.push_back(mkVert(p00, n00, t00, col));
            m.v.push_back(mkVert(p11, n11, t11, col));
            m.v.push_back(mkVert(p01, n01, t01, col));
        }
    }
}

inline void addBox(Mesh& m, const Vec3& center, const Vec3& ax, const Vec3& ay, const Vec3& az,
                   const Vec3& half, const Vec4& col) {
    struct Face { Vec3 axis; float sign; Vec3 u; Vec3 v; };
    Vec3 A = normalize(ax), B = normalize(ay), C = normalize(az);
    Face faces[6] = {
        {A, 1.0f, B, C}, {A, -1.0f, C, B},
        {B, 1.0f, C, A}, {B, -1.0f, A, C},
        {C, 1.0f, A, B}, {C, -1.0f, B, A},
    };
    for (const Face& f : faces) {
        Vec3 nrm = f.axis * f.sign;
        float hn = (f.axis.x != 0 ? half.x : (f.axis.y != 0 ? half.y : half.z));
        Vec3 base = center + nrm * std::fabs(hn);
        float hu = (f.u.x != 0 ? half.x : (f.u.y != 0 ? half.y : half.z)) * 0.5f;
        float hv = (f.v.x != 0 ? half.x : (f.v.y != 0 ? half.y : half.z)) * 0.5f;
        Vec3 p0 = base - f.u * hu - f.v * hv;
        Vec3 p1 = base + f.u * hu - f.v * hv;
        Vec3 p2 = base + f.u * hu + f.v * hv;
        Vec3 p3 = base - f.u * hu + f.v * hv;
        Vec2 u0{0, 0}, u1{1, 0}, u2{1, 1}, u3{0, 1};
        pushQuad(m, p0, p1, p2, p3, u0, u1, u2, u3, col);
    }
}

inline Mesh makeGateMesh() {
    Mesh m;
    const Vec4 metal{1, 1, 1, 0};
    const Vec4 glow{1, 1, 1, 1};
    // Main structural torus
    addTorus(m, 100.0f, 5.4f, 200, 16, 0.0f, metal);
    // Inner rim
    addTorus(m, 82.5f, 2.9f, 200, 10, 0.0f, metal);
    // Outer halo rails (emissive)
    addTorus(m, 111.0f, 1.55f, 200, 8, 0.0f, glow);
    // Front and back luminous rails
    addTorus(m, 97.5f, 1.05f, 200, 6, 7.0f, glow);
    addTorus(m, 97.5f, 1.05f, 200, 6, -7.0f, glow);
    addTorus(m, 90.0f, 0.8f, 200, 6, 6.0f, glow);

    // Radial fins
    for (int i = 0; i < 8; ++i) {
        float a = static_cast<float>(i) / 8.0f * TAU + PI / 8.0f;
        Vec3 radial{std::cos(a), std::sin(a), 0.0f};
        Vec3 tangent{-std::sin(a), std::cos(a), 0.0f};
        Vec3 center = radial * 94.0f;
        addBox(m, center, radial, tangent, {0, 0, 1}, {11.5f, 2.2f, 8.0f}, metal);
    }
    // Iris beads along the inner rim
    for (int i = 0; i < 24; ++i) {
        float a = static_cast<float>(i) / 24.0f * TAU;
        Vec3 radial{std::cos(a), std::sin(a), 0.0f};
        Vec3 tangent{-std::sin(a), std::cos(a), 0.0f};
        Vec3 center = radial * 86.5f + Vec3{0, 0, (i % 2 == 0) ? 4.5f : -4.5f};
        addBox(m, center, radial, tangent, {0, 0, 1}, {0.8f, 1.8f, 1.8f}, glow);
    }
    // Sensor vanes around the outside
    for (int i = 0; i < 16; ++i) {
        float a = static_cast<float>(i) / 16.0f * TAU + 0.19f;
        Vec3 radial{std::cos(a), std::sin(a), 0.0f};
        Vec3 tangent{-std::sin(a), std::cos(a), 0.0f};
        Vec3 center = radial * 113.5f;
        addBox(m, center, radial, tangent, {0, 0, 1}, {3.5f, 0.9f, 2.4f}, metal);
    }
    return m;
}

inline Mesh makeQuadMesh() {
    Mesh m;
    Vec4 col{1, 1, 1, 1};
    Vec3 n{0, 0, 1};
    Vec3 a{-1, -1, 0}, b{1, -1, 0}, c{1, 1, 0}, d{-1, 1, 0};
    m.v.push_back(mkVert(a, n, {0, 0}, col));
    m.v.push_back(mkVert(b, n, {1, 0}, col));
    m.v.push_back(mkVert(c, n, {1, 1}, col));
    m.v.push_back(mkVert(a, n, {0, 0}, col));
    m.v.push_back(mkVert(c, n, {1, 1}, col));
    m.v.push_back(mkVert(d, n, {0, 1}, col));
    return m;
}

// ---------------------------------------------------------------------------
// Warped ocean grid + Nyx-9 racing speedboat
// ---------------------------------------------------------------------------

// Maps a uniform parameter in [-1,1] through a piecewise-linear focal warp:
// the central band is dense, the open ocean toward the horizon is coarse.
inline float oceanWarpAxis(float s, float denseHalf, float denseFrac, float maxHalf) {
    float a = std::fabs(s);
    float sign = s < 0.0f ? -1.0f : 1.0f;
    if (a <= denseFrac) return sign * (a / denseFrac) * denseHalf;
    float t = (a - denseFrac) / (1.0f - denseFrac);
    return sign * (denseHalf + (maxHalf - denseHalf) * t);
}

inline Mesh makeOceanMesh(int nx, int nz) {
    Mesh m;
    Vec4 col{1, 1, 1, 1};
    const float xDense = 760.0f, xFrac = 0.80f, xMax = 9000.0f;
    const float zDense = 1700.0f, zFrac = 0.82f, zMax = 9000.0f, zCenter = -200.0f;
    for (int iz = 0; iz < nz; ++iz) {
        float sa0 = -1.0f + 2.0f * static_cast<float>(iz) / nz;
        float sa1 = -1.0f + 2.0f * static_cast<float>(iz + 1) / nz;
        float z0 = zCenter + oceanWarpAxis(sa0, zDense, zFrac, zMax);
        float z1 = zCenter + oceanWarpAxis(sa1, zDense, zFrac, zMax);
        for (int ix = 0; ix < nx; ++ix) {
            float sb0 = -1.0f + 2.0f * static_cast<float>(ix) / nx;
            float sb1 = -1.0f + 2.0f * static_cast<float>(ix + 1) / nx;
            float x0 = oceanWarpAxis(sb0, xDense, xFrac, xMax);
            float x1 = oceanWarpAxis(sb1, xDense, xFrac, xMax);
            Vec3 p00{x0, 0, z0}, p10{x1, 0, z0}, p01{x0, 0, z1}, p11{x1, 0, z1};
            Vec3 n{0, 1, 0};
            Vec2 u00{x0, z0}, u10{x1, z0}, u01{x0, z1}, u11{x1, z1};
            m.v.push_back(mkVert(p00, n, u00, col));
            m.v.push_back(mkVert(p11, n, u11, col));
            m.v.push_back(mkVert(p10, n, u10, col));
            m.v.push_back(mkVert(p00, n, u00, col));
            m.v.push_back(mkVert(p01, n, u01, col));
            m.v.push_back(mkVert(p11, n, u11, col));
        }
    }
    return m;
}

// A 14-metre offshore racing speedboat. The first colour channel stores a
// material id interpreted by fs_boat in shaders/scene.wgsl:
// 0 primary paint, 1 accent paint, 2 teak deck, 3 carbon, 4 glass, 5 chrome,
// 6 emissive accent, 7 cockpit vinyl, 8 driver suit, 9 driver helmet.
inline Mesh makeBoatMesh() {
    Mesh m;
    auto K = [](int kind) { return Vec4{static_cast<float>(kind), 0.0f, 0.0f, 1.0f}; };

    // Oriented box with a material id.
    auto box = [&](const Vec3& center, const Vec3& ax, const Vec3& ay, const Vec3& az,
                   const Vec3& half, int kind) {
        Vec3 A = normalize(ax), B = normalize(ay), C = normalize(az);
        Vec3 axes[3] = {A, B, C};
        float hs[3] = {half.x, half.y, half.z};
        Vec4 code = K(kind);
        for (int a = 0; a < 3; ++a) {
            for (int side = -1; side <= 1; side += 2) {
                int u = (a + 1) % 3, v = (a + 2) % 3;
                Vec3 n = axes[a] * static_cast<float>(side);
                Vec3 base = center + n * hs[a];
                Vec3 U = axes[u] * hs[u], V = axes[v] * hs[v];
                pushQuad(m, base - U - V, base + U - V, base + U + V, base - U + V,
                         {0, 0}, {1, 0}, {1, 1}, {0, 1}, code);
            }
        }
    };
    auto boxAA = [&](const Vec3& center, const Vec3& half, int kind) {
        box(center, Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}, half, kind);
    };
    auto sphere = [&](const Vec3& center, float radius, int kind, int segs, int rings) {
        Vec4 code = K(kind);
        for (int r = 0; r < rings; ++r) {
            float v0 = static_cast<float>(r) / rings, v1 = static_cast<float>(r + 1) / rings;
            float ph0 = (v0 - 0.5f) * PI, ph1 = (v1 - 0.5f) * PI;
            for (int s = 0; s < segs; ++s) {
                float u0 = static_cast<float>(s) / segs, u1 = static_cast<float>(s + 1) / segs;
                auto P = [&](float ph, float th) {
                    float cp = std::cos(ph);
                    return center + Vec3{cp * std::cos(th), std::sin(ph), cp * std::sin(th)} * radius;
                };
                Vec3 p00 = P(ph0, u0 * TAU), p01 = P(ph0, u1 * TAU), p10 = P(ph1, u0 * TAU), p11 = P(ph1, u1 * TAU);
                pushTri(m, p00, p10, p11, {0, 0}, {0, 1}, {1, 1}, code);
                pushTri(m, p00, p11, p01, {0, 0}, {1, 1}, {1, 0}, code);
            }
        }
    };

    // Hull stations from bow (+Z) to transom.
    const float zList[] = {7.6f, 6.8f, 5.8f, 4.7f, 3.6f, 2.5f, 1.5f, 0.9f, -0.2f, -1.4f, -2.6f, -3.3f, -4.4f, -5.4f, -6.2f};
    constexpr int NS = sizeof(zList) / sizeof(zList[0]);
    struct Station { float z, hb, deckY, cy, ch, ky; };
    Station st[NS];
    for (int i = 0; i < NS; ++i) {
        float s = clampf((7.6f - zList[i]) / 13.8f, 0.0f, 1.0f);
        float hb = (s < 0.6f) ? 1.78f * std::pow(std::sin(s / 0.6f * PI * 0.5f), 0.72f) + 0.03f
                              : 1.78f - (s - 0.6f) * 0.55f;
        float deckY = 1.20f + 0.06f * std::sin(s * PI) + 0.04f * (1.0f - s);
        float ky = -0.15f - 0.50f * std::sin(std::min(1.0f, s / 0.55f) * PI * 0.5f) + 0.14f * smoothstepf(0.7f, 1.0f, s);
        float cy = 0.04f + 0.03f * std::sin(s * PI);
        float ch = hb * 0.80f;
        st[i] = {zList[i], hb, deckY, cy, ch, ky};
    }
    auto P = [&](const Station& s, float x, float y) { return Vec3{x, y, s.z}; };
    auto lerpY = [](float a, float b, float t) { return a + (b - a) * t; };

    for (int i = 0; i < NS - 1; ++i) {
        const Station& a = st[i];
        const Station& b = st[i + 1];
        for (int side = -1; side <= 1; side += 2) {
            float sf = static_cast<float>(side);
            Vec3 ka = P(a, 0, a.ky), kb = P(b, 0, b.ky);
            Vec3 ca = P(a, sf * a.ch, a.cy), cb = P(b, sf * b.ch, b.cy);
            Vec3 da = P(a, sf * a.hb, a.deckY), db = P(b, sf * b.hb, b.deckY);
            // Dark running surface below the chine.
            pushQuad(m, ka, kb, cb, ca, {0, 0}, {0, 1}, {1, 1}, {1, 0}, K(3));
            // Topsides: paint, accent stripe, paint.
            Vec3 a1 = lerp(ca, da, 0.34f), b1 = lerp(cb, db, 0.34f);
            Vec3 a2 = lerp(ca, da, 0.61f), b2 = lerp(cb, db, 0.61f);
            pushQuad(m, ca, cb, b1, a1, {0, 0}, {0, 1}, {1, 1}, {1, 0}, K(0));
            pushQuad(m, a1, b1, b2, a2, {0, 0}, {0, 1}, {1, 1}, {1, 0}, K(1));
            pushQuad(m, a2, b2, db, da, {0, 0}, {0, 1}, {1, 1}, {1, 0}, K(0));
        }
    }

    // Teak decks, centre stripe, and gunwales around the open cockpit.
    auto crown = [](const Station& s) { return s.deckY + 0.07f; };
    for (int i = 0; i < NS - 1; ++i) {
        const Station& a = st[i];
        const Station& b = st[i + 1];
        bool fore = (a.z >= 0.895f && b.z >= 0.895f);
        bool aft = (a.z <= -3.295f && b.z <= -3.295f);
        if (fore || aft) {
            Vec3 al = P(a, -a.hb, a.deckY), ar = P(a, a.hb, a.deckY);
            Vec3 bl = P(b, -b.hb, b.deckY), br = P(b, b.hb, b.deckY);
            Vec3 am = P(a, 0, crown(a)), bm = P(b, 0, crown(b));
            pushQuad(m, al, am, bm, bl, {0, 0}, {1, 0}, {1, 1}, {0, 1}, K(2));
            pushQuad(m, am, ar, br, bm, {1, 0}, {0, 0}, {0, 1}, {1, 1}, K(2));
            if (a.hb > 0.28f && b.hb > 0.28f) {
                Vec3 s0 = P(a, -0.115f, crown(a) + 0.018f), s1 = P(a, 0.115f, crown(a) + 0.018f);
                Vec3 t0 = P(b, -0.115f, crown(b) + 0.018f), t1 = P(b, 0.115f, crown(b) + 0.018f);
                pushQuad(m, s0, t0, t1, s1, {0, 0}, {0, 1}, {1, 1}, {1, 0}, K(1));
            }
        }
    }

    // Cockpit tub: gunwale rails, inner walls, floor, and bulkheads.
    const float floorY = 0.26f;
    for (int i = 7; i <= 10; ++i) { // stations 7..11 span the cockpit
        const Station& a = st[i];
        const Station& b = st[i + 1];
        {
            for (int side = -1; side <= 1; side += 2) {
                float sf = static_cast<float>(side);
                float ai = std::max(0.86f, a.hb - 0.28f), bi = std::max(0.86f, b.hb - 0.28f);
                Vec3 ad = P(a, sf * a.hb, a.deckY + 0.025f), bd = P(b, sf * b.hb, b.deckY + 0.025f);
                Vec3 aiTop = P(a, sf * ai, a.deckY + 0.025f), biTop = P(b, sf * bi, b.deckY + 0.025f);
                pushQuad(m, ad, bd, biTop, aiTop, {0, 0}, {0, 1}, {1, 1}, {1, 0}, K(0));
                Vec3 aiBot = P(a, sf * ai, floorY), biBot = P(b, sf * bi, floorY);
                pushQuad(m, aiTop, biTop, biBot, aiBot, {0, 0}, {0, 1}, {1, 1}, {1, 0}, K(7));
            }
            Vec3 fl0 = P(a, -(a.hb - 0.28f > 0.86f ? a.hb - 0.28f : 0.86f), floorY);
            Vec3 fr0 = P(a, (a.hb - 0.28f > 0.86f ? a.hb - 0.28f : 0.86f), floorY);
            Vec3 fl1 = P(b, -(b.hb - 0.28f > 0.86f ? b.hb - 0.28f : 0.86f), floorY);
            Vec3 fr1 = P(b, (b.hb - 0.28f > 0.86f ? b.hb - 0.28f : 0.86f), floorY);
            pushQuad(m, fl0, fl1, fr1, fr0, {0, 0}, {0, 1}, {1, 1}, {1, 0}, K(7));
        }
    }
    // Bulkheads.
    {
        const Station& a = st[7]; // z = 0.9
        float ai = std::max(0.86f, a.hb - 0.28f);
        pushQuad(m, Vec3{-ai, floorY, a.z - 0.02f}, Vec3{ai, floorY, a.z - 0.02f},
                 Vec3{ai, a.deckY, a.z - 0.02f}, Vec3{-ai, a.deckY, a.z - 0.02f},
                 {0, 0}, {1, 0}, {1, 1}, {0, 1}, K(3));
        const Station& c = st[11]; // z = -3.3
        float ci = std::max(0.86f, c.hb - 0.28f);
        pushQuad(m, Vec3{-ci, floorY, c.z + 0.02f}, Vec3{ci, floorY, c.z + 0.02f},
                 Vec3{ci, c.deckY, c.z + 0.02f}, Vec3{-ci, c.deckY, c.z + 0.02f},
                 {0, 0}, {1, 0}, {1, 1}, {0, 1}, K(3));
    }

    // Aft sun pad and engine hatch.
    boxAA(Vec3{0, st[11].deckY + 0.09f, -4.78f}, Vec3{1.02f, 0.07f, 0.92f}, 1);
    boxAA(Vec3{0, st[11].deckY + 0.16f, -4.78f}, Vec3{0.55f, 0.025f, 0.62f}, 3);

    // Bucket seats and a driver.
    const Vec3 backAy = normalize(Vec3{0, 0.955f, -0.296f});
    const Vec3 backAx{1, 0, 0};
    const Vec3 backAz = normalize(cross(backAx, backAy));
    for (int side = -1; side <= 1; side += 2) {
        float x = 0.49f * static_cast<float>(side);
        boxAA(Vec3{x, 0.55f, -1.68f}, Vec3{0.33f, 0.12f, 0.40f}, 7);
        box(Vec3{x, 0.94f, -2.06f}, backAx, backAy, backAz, Vec3{0.33f, 0.35f, 0.105f}, 7);
        box(Vec3{x, 1.27f, -2.17f}, backAx, backAy, backAz, Vec3{0.24f, 0.07f, 0.115f}, 1);
    }
    // Driver in the port seat.
    {
        float dx = -0.49f;
        const Vec3 torsoAy = normalize(Vec3{0, 1.0f, 0.10f});
        const Vec3 torsoAx{1, 0, 0};
        const Vec3 torsoAz = normalize(cross(torsoAx, torsoAy));
        box(Vec3{dx, 1.03f, -1.61f}, torsoAx, torsoAy, torsoAz, Vec3{0.22f, 0.27f, 0.16f}, 8);
        sphere(Vec3{dx, 1.53f, -1.58f}, 0.27f, 9, 10, 6);
        boxAA(Vec3{dx, 1.56f, -1.33f}, Vec3{0.155f, 0.07f, 0.035f}, 3); // visor
        // Forearms reaching for the wheel.
        Vec3 shoulderL = Vec3{dx - 0.25f, 1.20f, -1.52f}, handL = Vec3{dx - 0.17f, 1.24f, -0.62f};
        Vec3 shoulderR = Vec3{dx + 0.25f, 1.20f, -1.52f}, handR = Vec3{dx + 0.17f, 1.24f, -0.62f};
        Vec3 dirL = normalize(handL - shoulderL), dirR = normalize(handR - shoulderR);
        box((shoulderL + handL) * 0.5f, Vec3{1, 0, 0}, dirL, normalize(cross(Vec3{1, 0, 0}, dirL)),
            Vec3{0.075f, length(handL - shoulderL) * 0.5f, 0.075f}, 8);
        box((shoulderR + handR) * 0.5f, Vec3{1, 0, 0}, dirR, normalize(cross(Vec3{1, 0, 0}, dirR)),
            Vec3{0.075f, length(handR - shoulderR) * 0.5f, 0.075f}, 8);
    }

    // Dashboard, glowing instruments, wheel.
    boxAA(Vec3{0, 1.10f, 0.72f}, Vec3{0.92f, 0.07f, 0.16f}, 3);
    boxAA(Vec3{-0.49f, 1.23f, 0.58f}, Vec3{0.17f, 0.018f, 0.02f}, 6);
    boxAA(Vec3{0.05f, 1.23f, 0.58f}, Vec3{0.24f, 0.018f, 0.02f}, 6);

    // Wrap-around windscreen (tinted glass + carbon frame).
    {
        const float baseY = 1.31f, baseZ = 0.86f, topY = 1.88f, topZ = 0.34f;
        Vec3 cBase{0, baseY + 0.02f, baseZ}, cTop{0, topY + 0.02f, topZ};
        for (int side = -1; side <= 1; side += 2) {
            float sf = static_cast<float>(side);
            Vec3 oBase{sf * 1.06f, baseY, baseZ - 0.02f};
            Vec3 oTop{sf * 0.88f, topY, topZ + 0.03f};
            if (side < 0) pushQuad(m, oBase, cBase, cTop, oTop, {0, 0}, {1, 0}, {1, 1}, {0, 1}, K(4));
            else pushQuad(m, cBase, oBase, oTop, cTop, {0, 0}, {1, 0}, {1, 1}, {0, 1}, K(4));
            Vec3 mid = (oBase + oTop) * 0.5f;
            Vec3 along = normalize(oTop - oBase);
            box(mid, Vec3{1, 0, 0}, along, normalize(cross(Vec3{1, 0, 0}, along)),
                Vec3{0.032f, length(oTop - oBase) * 0.5f + 0.02f, 0.045f}, 3);
        }
        box(Vec3{0, topY + 0.015f, topZ + 0.01f}, Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1},
            Vec3{0.90f, 0.032f, 0.04f}, 3);
        box(Vec3{0, baseY - 0.005f, baseZ}, Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1},
            Vec3{1.08f, 0.028f, 0.035f}, 3);
    }
    // Steering wheel.
    box(Vec3{-0.49f, 1.25f, -0.40f}, Vec3{1, 0, 0}, normalize(Vec3{0, 0.94f, -0.34f}), normalize(Vec3{0, 0.34f, 0.94f}),
        Vec3{0.17f, 0.16f, 0.028f}, 3);

    // Twin outboard powerheads, mid sections and lower units.
    for (int side = -1; side <= 1; side += 2) {
        float x = 0.67f * static_cast<float>(side);
        boxAA(Vec3{x, 1.06f, -6.78f}, Vec3{0.37f, 0.42f, 0.58f}, 3);
        boxAA(Vec3{x, 1.50f, -6.73f}, Vec3{0.30f, 0.10f, 0.47f}, 1);
        boxAA(Vec3{x, 0.22f, -6.95f}, Vec3{0.15f, 0.50f, 0.20f}, 3);
        boxAA(Vec3{x, -0.28f, -6.98f}, Vec3{0.10f, 0.24f, 0.32f}, 3);
        boxAA(Vec3{x - 0.17f, 0.55f, -7.30f}, Vec3{0.065f, 0.065f, 0.10f}, 5);
        boxAA(Vec3{x + 0.17f, 0.55f, -7.30f}, Vec3{0.065f, 0.065f, 0.10f}, 5);
    }

    // Rear wing with accent endplates and a thin light bar.
    for (int side = -1; side <= 1; side += 2) {
        float x = 0.86f * static_cast<float>(side);
        boxAA(Vec3{x, 1.57f, -6.38f}, Vec3{0.038f, 0.21f, 0.14f}, 3);
        boxAA(Vec3{1.56f * static_cast<float>(side), 1.90f, -6.36f}, Vec3{0.035f, 0.19f, 0.29f}, 1);
    }
    boxAA(Vec3{0, 1.86f, -6.36f}, Vec3{1.52f, 0.042f, 0.28f}, 3);
    boxAA(Vec3{0, 1.912f, -6.28f}, Vec3{1.40f, 0.016f, 0.15f}, 1);
    boxAA(Vec3{0, 1.865f, -6.645f}, Vec3{1.48f, 0.020f, 0.020f}, 6);

    // Bow running light.
    boxAA(Vec3{0, st[1].deckY + 0.13f, 6.78f}, Vec3{0.07f, 0.03f, 0.12f}, 6);

    return m;
}

// ---------------------------------------------------------------------------
// Procedural world
// ---------------------------------------------------------------------------

struct World {
    CameraPath pathA;
    CameraPath pathB;

    Vec3 gateACenter;
    Vec3 gateANormal;
    Vec3 portalCenter;
    Vec3 portalNormal;
    const float gateAScale = 1.0f;
    const float gateBScale = 1.78f;
    const float energyAScale = 82.0f;
    const float energyBScale = 82.0f * 1.78f;

    Mesh planetMesh;
    Mesh ringMesh;
    Mesh oceanMesh;
    Mesh boatMesh;
    Mesh gateMesh;
    Mesh crystalMesh;
    Mesh quadMesh;
    Mesh rockMesh[4];

    std::vector<Instance> rocksA[4];
    std::vector<Instance> crystalsA;
    std::vector<Instance> rocksB[4];
    std::vector<Instance> crystalsB;

    size_t rockCountA() const {
        size_t n = 0; for (int i = 0; i < 4; ++i) n += rocksA[i].size(); return n;
    }
    size_t rockCountB() const {
        size_t n = 0; for (int i = 0; i < 4; ++i) n += rocksB[i].size(); return n;
    }

    bool pathClearA(const Vec3& p, float radius) const {
        for (float t = 0.0f; t <= T_GATE_END + 0.001f; t += 0.055f) {
            Vec3 q = pathA.sample(t).pos;
            if (length(q - p) < radius) return false;
        }
        return true;
    }

    bool pathClearB(const Vec3& p, float radius) const {
        for (float t = T_WARP_A_END; t <= T_NYX_END + 0.001f; t += 0.055f) {
            Vec3 q = pathB.sample(t).pos;
            if (length(q - p) < radius) return false;
        }
        return true;
    }

    bool pathClearBColumn(const Vec3& baseLocal, float height, float radius, float pad) const {
        Vec3 base = baseLocal + B_BASE;
        Vec3 top = base + Vec3{0, height, 0};
        for (float t = T_WARP_A_END; t <= T_NYX_END + 0.001f; t += 0.055f) {
            Vec3 q = pathB.sample(t).pos;
            if (distPointSegment(q, base, top) < radius + pad) return false;
        }
        float pdx = baseLocal.x - PORTAL_B_LOCAL.x;
        float pdz = baseLocal.z - PORTAL_B_LOCAL.z;
        if (std::sqrt(pdx * pdx + pdz * pdz) < 255.0f) return false;
        if (baseLocal.z > 3050.0f || baseLocal.z < -3100.0f) return false;
        if (std::fabs(baseLocal.x) > 2950.0f) return false;
        return true;
    }

    void build() {
        buildPaths();
        buildMeshes();
        buildAsteroidFieldA();
        buildOceanWorldB();
        std::printf("[world] A rocks=%zu crystals=%zu | B rocks=%zu crystals=%zu\n",
                    rockCountA(), crystalsA.size(), rockCountB(), crystalsB.size());
    }

    void buildPaths() {
        pathA.keys = {
            {0.0f,  {700, 360, 1500},   {-250, -250, -1600}, 52.0f, -1.0f},
            {3.5f,  {540, 140, 850},    {-350, -450, -2400}, 55.0f, -3.0f},
            {7.0f,  {430, -260, 260},   {-550, -600, -2700}, 58.0f, -5.0f},
            {10.5f, {520, -590, -380},  {-680, -680, -3100}, 62.0f, -7.0f},
            {14.0f, {700, -640, -920},  {-650, -720, -3250}, 64.0f, -8.0f},
            {17.5f, {650, -620, -1330}, {-350, -650, -2900}, 62.0f, 0.0f},
            {20.5f, {520, -575, -1600}, {60, -540, -2150},   60.0f, 3.0f},
            {23.5f, {380, -545, -1810}, {70, -500, -2100},   56.0f, 1.0f},
            {25.8f, {220, -520, -1960}, {70, -500, -2100},   54.0f, 0.0f},
            {27.2f, {125, -506, -2042}, {70, -500, -2100},   52.0f, 0.0f},
            {28.0f, {70, -500, -2100},  {40, -497, -2130},   50.0f, 0.0f},
        };
        pathA.build();
        gateACenter = pathA.sample(T_GATE_END).pos;
        CamSample gs = pathA.sample(T_GATE_END);
        gateANormal = normalize(gs.target - gs.pos);

        pathB.keys = {
            {36.0f, B_BASE + Vec3{0, 720, 2700},     B_BASE + Vec3{0, 250, 1200},   60.0f, 0.0f},
            {38.5f, B_BASE + Vec3{40, 380, 2000},    B_BASE + Vec3{20, 150, 900},   62.0f, 2.0f},
            {41.0f, B_BASE + Vec3{-60, 100, 1350},   B_BASE + Vec3{0, 80, 400},     66.0f, -3.0f},
            {44.0f, B_BASE + Vec3{90, 27, 950},      B_BASE + Vec3{20, 58, 100},    68.0f, 4.0f},
            {47.0f, B_BASE + Vec3{-80, 25, 560},     B_BASE + Vec3{-20, 64, -300},  68.0f, -5.0f},
            {50.0f, B_BASE + Vec3{60, 32, 170},      B_BASE + Vec3{10, 72, -600},   66.0f, 4.0f},
            {53.0f, B_BASE + Vec3{-60, 104, -200},   B_BASE + Vec3{0, 170, -900},   64.0f, -3.0f},
            {56.0f, B_BASE + Vec3{40, 200, -520},    B_BASE + Vec3{0, 300, -1200},  60.0f, 2.0f},
            {58.5f, B_BASE + Vec3{-10, 310, -850},   B_BASE + Vec3{0, 355, -1400},  56.0f, 0.0f},
            {60.2f, B_BASE + Vec3{0, 345, -1140},    B_BASE + Vec3{0, 360, -1450},  52.0f, 0.0f},
            {62.0f, B_BASE + Vec3{0, 360, -1400},    B_BASE + Vec3{0, 360, -1500},  48.0f, 0.0f},
        };
        pathB.build();
        portalCenter = pathB.sample(T_NYX_END).pos;
        CamSample ps = pathB.sample(T_NYX_END);
        portalNormal = normalize(ps.target - ps.pos);
    }

    void buildMeshes() {
        planetMesh = makeSphere(72, 112);
        ringMesh = makeRingMesh(26, 320);
        oceanMesh = makeOceanMesh(232, 336);
        boatMesh = makeBoatMesh();
        gateMesh = makeGateMesh();
        crystalMesh = makeCrystalMesh();
        quadMesh = makeQuadMesh();
        rockMesh[0] = makeRockMesh(11u, 4);
        rockMesh[1] = makeRockMesh(29u, 2);
        rockMesh[2] = makeRockMesh(47u, 3);
        rockMesh[3] = makeRockMesh(71u, 4);
    }

    static Vec4 hue4(const Hue& h, float seed, float bright = 1.0f) {
        return {(h.r) * bright, (h.g) * bright, (h.b) * bright, seed};
    }

    static Instance rockInstance(Rng& rng, const Vec3& pos, float radius, int variant) {
        Mat4 rot = rotateAxis(rng.onSphere(), rng.range(0.0f, TAU));
        Mat4 model = translate(pos) * rot * scaleM(radius);
        const Hue& h = HUES_A[rng.rangeInt(0, 4)];
        Vec4 color{h.r, h.g, h.b, rng.range(0.0f, 100.0f)};
        Vec4 params{rng.next(), 0.0f, 0.0f, 0.0f};
        (void)variant;
        return mkInstance(model, color, params);
    }

    static Instance rockInstanceB(Rng& rng, const Vec3& pos, float radius, int variant) {
        Mat4 rot = rotateAxis(rng.onSphere(), rng.range(0.0f, TAU));
        if (rng.next() < 0.6f) rot = rotateAxis(Vec3{0, 1, 0}, rng.range(0.0f, TAU)) * rotateX(rng.range(-0.2f, 0.2f));
        Mat4 model = translate(pos) * rot * scaleM(radius);
        const Hue& h = HUES_B[rng.rangeInt(0, 4)];
        Vec4 color{h.r, h.g, h.b, rng.range(0.0f, 100.0f)};
        Vec4 params{rng.next(), 1.0f, 0.0f, 0.0f};
        (void)variant;
        return mkInstance(model, color, params);
    }

    void crystalClusterA(const Vec3& center, float baseRadius, int count, float sMin, float sMax, Rng& rng,
                         const Hue& hue, bool upward = false) {
        for (int i = 0; i < count; ++i) {
            float scale = rng.range(sMin, sMax);
            Vec3 dir;
            if (upward) {
                dir = normalize(Vec3{rng.range(-0.55f, 0.55f), 1.0f, rng.range(-0.55f, 0.55f)});
            } else {
                dir = normalize(rng.onSphere() * 0.8f + Vec3{0.0f, rng.range(-0.2f, 0.5f), 0.0f});
            }
            Vec3 cpos = center + dir * (baseRadius * 0.72f + scale * 0.60f);
            Mat4 rot = rotationFromUp(dir, rng.range(0.0f, TAU));
            Mat4 model = translate(cpos) * rot * scaleM(scale);
            float jitter = rng.range(0.75f, 1.15f);
            Hue hh{clampf(hue.r * jitter + rng.range(-0.06f, 0.06f), 0.0f, 1.0f),
                   clampf(hue.g * jitter + rng.range(-0.06f, 0.06f), 0.0f, 1.0f),
                   clampf(hue.b * jitter + rng.range(-0.06f, 0.06f), 0.0f, 1.0f)};
            crystalsA.push_back(mkInstance(model, hue4(hh, rng.range(0.0f, 100.0f)),
                                           Vec4{rng.next(), rng.range(0.8f, 1.25f), 0.0f, 0.0f}));
        }
        // A couple of tiny shards floating near the cluster for extra sparkle.
        for (int i = 0; i < 2; ++i) {
            float scale = rng.range(sMin * 0.35f, sMin * 0.7f);
            Vec3 off = rng.onSphere() * (baseRadius * 1.35f + scale * 2.0f);
            Mat4 model = translate(center + off) * rotationFromUp(rng.onSphere(), rng.range(0.0f, TAU)) * scaleM(scale);
            crystalsA.push_back(mkInstance(model, hue4(hue, rng.range(0.0f, 100.0f)),
                                           Vec4{rng.next(), rng.range(0.7f, 1.1f), 0.0f, 0.0f}));
        }
    }

    void crystalClusterB(const Vec3& baseWorld, float sMin, float sMax, int count, Rng& rng, const Hue& hue,
                         float spread, float yOffset = 0.0f) {
        for (int i = 0; i < count; ++i) {
            float scale = (i == 0) ? rng.range(lerpf(sMin, sMax, 0.5f), sMax) : rng.range(sMin, sMax * 0.85f);
            float offX = (i == 0) ? 0.0f : rng.range(-spread, spread);
            float offZ = (i == 0) ? 0.0f : rng.range(-spread, spread);
            Vec3 dir = normalize(Vec3{rng.range(-0.20f, 0.20f), 1.0f, rng.range(-0.20f, 0.20f)});
            Vec3 basePoint = baseWorld + Vec3{offX, yOffset, offZ};
            Vec3 cpos = basePoint + dir * (scale * 0.74f);
            Mat4 rot = rotationFromUp(dir, rng.range(0.0f, TAU));
            Mat4 model = translate(cpos) * rot * scaleM(scale);
            float jitter = rng.range(0.8f, 1.15f);
            Hue hh{clampf(hue.r * jitter + rng.range(-0.05f, 0.05f), 0.0f, 1.0f),
                   clampf(hue.g * jitter + rng.range(-0.05f, 0.05f), 0.0f, 1.0f),
                   clampf(hue.b * jitter + rng.range(-0.05f, 0.05f), 0.0f, 1.0f)};
            crystalsB.push_back(mkInstance(model, hue4(hh, rng.range(0.0f, 100.0f)),
                                           Vec4{rng.next(), rng.range(0.85f, 1.25f), 0.0f, 0.0f}));
        }
    }

    void buildAsteroidFieldA() {
        Rng rng(1337u);
        struct Placed { Vec3 p; float r; };
        std::vector<Placed> placed;
        auto spaced = [&](const Vec3& p, float r, float k) {
            for (const Placed& o : placed) {
                if (length(p - o.p) < (r + o.r) * k) return false;
            }
            return true;
        };

        // Near-field asteroids lining the flight corridor.
        int nearCount = 0;
        for (int tries = 0; tries < 24000 && nearCount < 104; ++tries) {
            float t = rng.range(0.2f, 21.9f);
            CamSample cs = pathA.sample(t);
            Vec3 fwd = normalize(cs.target - cs.pos);
            Vec3 side = rng.onSphere();
            side = normalize(side - fwd * dot(side, fwd) * rng.range(0.15f, 0.88f));
            float dist = rng.range(32.0f, 190.0f);
            Vec3 pos = cs.pos + side * dist;
            float radius = rng.range(2.0f, 8.0f);
            if (rng.next() < 0.10f) radius *= rng.range(1.5f, 2.1f);
            bool withCrystals = rng.next() < 0.30f;
            float reach = withCrystals ? radius * 1.35f + 3.0f : 0.0f;
            if (!pathClearA(pos, radius * 1.5f + reach + 23.0f)) continue;
            if (length(pos - A_PLANET_CENTER) < A_PLANET_RADIUS + radius * 2.3f + 60.0f) continue;
            if (length(pos - gateACenter) < 200.0f + radius * 2.6f) continue;
            if (!spaced(pos, radius * 1.7f, 1.25f)) continue;

            int variant = rng.rangeInt(0, 3);
            rocksA[variant].push_back(rockInstance(rng, pos, radius, variant));
            placed.push_back({pos, radius * 1.7f});
            ++nearCount;
            if (withCrystals) {
                const Hue& hue = HUES_A[rng.rangeInt(0, 4)];
                crystalClusterA(pos, radius * 0.9f, rng.rangeInt(3, 6),
                                std::max(0.8f, radius * 0.19f), std::max(1.3f, radius * 0.46f), rng, hue, false);
            }
        }

        // Distant giants and mid-field debris.
        int farCount = 0;
        for (int tries = 0; tries < 12000 && farCount < 58; ++tries) {
            Vec3 pos{rng.range(-1700.0f, 1850.0f), rng.range(-900.0f, 1350.0f), rng.range(-2350.0f, 1900.0f)};
            float radius = rng.range(34.0f, 118.0f);
            if (!pathClearA(pos, radius * 2.2f + 200.0f)) continue;
            if (length(pos - A_PLANET_CENTER) < A_PLANET_RADIUS + radius * 2.4f + 90.0f) continue;
            if (length(pos - gateACenter) < 300.0f + radius * 2.6f) continue;
            if (pos.z < 420.0f && pos.y < -300.0f) continue;
            if (!spaced(pos, radius * 1.6f, 1.35f)) continue;
            int variant = rng.rangeInt(0, 3);
            rocksA[variant].push_back(rockInstance(rng, pos, radius, variant));
            placed.push_back({pos, radius * 1.6f});
            ++farCount;
            if (rng.next() < 0.34f) {
                const Hue& hue = HUES_A[rng.rangeInt(0, 4)];
                crystalClusterA(pos, radius * 0.95f, rng.rangeInt(2, 4), radius * 0.22f, radius * 0.52f, rng, hue, false);
            }
        }

        // Loose crystals drifting in the corridor.
        int loose = 0;
        for (int tries = 0; tries < 3000 && loose < 22; ++tries) {
            float t = rng.range(0.5f, 22.5f);
            CamSample cs = pathA.sample(t);
            Vec3 fwd = normalize(cs.target - cs.pos);
            Vec3 side = rng.onSphere();
            side = normalize(side - fwd * dot(side, fwd) * rng.range(0.1f, 0.8f));
            Vec3 pos = cs.pos + side * rng.range(28.0f, 130.0f);
            float scale = rng.range(0.7f, 2.6f);
            if (!pathClearA(pos, scale * 2.6f + 19.0f)) continue;
            if (length(pos - gateACenter) < 150.0f) continue;
            const Hue& hue = HUES_A[rng.rangeInt(0, 4)];
            crystalsA.push_back(mkInstance(translate(pos) * rotationFromUp(rng.onSphere(), rng.range(0.0f, TAU)) * scaleM(scale),
                                           hue4(hue, rng.range(0.0f, 100.0f)),
                                           Vec4{rng.next(), 1.0f, 0.0f, 0.0f}));
            ++loose;
        }
    }

    bool addTowerB(const Vec3& baseLocal, Rng& rng, float rockScaleMin, float rockScaleMax,
                   float crystalScaleMin, float crystalScaleMax, int crystalCount) {
        float rockScale = rng.range(rockScaleMin, rockScaleMax);
        float maxCrystal = crystalScaleMax;
        float totalHeight = rockScale * 0.85f + maxCrystal * 2.5f;
        float radius = std::max(rockScale * 1.05f, maxCrystal * 0.95f + rockScale * 0.42f);
        if (!pathClearBColumn(baseLocal, totalHeight, radius, 28.0f)) return false;
        Vec3 worldBase = baseLocal + B_BASE;
        int variant = rng.rangeInt(0, 3);
        Vec3 rockPos = worldBase + Vec3{0.0f, rockScale * 0.12f, 0.0f};
        rocksB[variant].push_back(rockInstanceB(rng, rockPos, rockScale, variant));
        const Hue& hue = HUES_B[rng.rangeInt(0, 4)];
        // A few crystal spires grow from the crown of the island.
        for (int i = 0; i < crystalCount; ++i) {
            float scale = (i == 0) ? rng.range(lerpf(crystalScaleMin, crystalScaleMax, 0.55f), crystalScaleMax)
                                   : rng.range(crystalScaleMin, crystalScaleMax * 0.8f);
            Vec3 offset{rng.range(-rockScale * 0.42f, rockScale * 0.42f),
                        rockScale * rng.range(0.45f, 0.75f),
                        rng.range(-rockScale * 0.42f, rockScale * 0.42f)};
            Vec3 cpos = worldBase + offset + Vec3{0.0f, scale * 0.74f, 0.0f};
            Vec3 dir = normalize(Vec3{rng.range(-0.18f, 0.18f), 1.0f, rng.range(-0.18f, 0.18f)});
            Mat4 model = translate(cpos) * rotationFromUp(dir, rng.range(0.0f, TAU)) * scaleM(scale);
            Hue hh{clampf(hue.r + rng.range(-0.08f, 0.08f), 0.0f, 1.0f),
                   clampf(hue.g + rng.range(-0.08f, 0.08f), 0.0f, 1.0f),
                   clampf(hue.b + rng.range(-0.08f, 0.08f), 0.0f, 1.0f)};
            crystalsB.push_back(mkInstance(model, hue4(hh, rng.range(0.0f, 100.0f)),
                                           Vec4{rng.next(), rng.range(0.9f, 1.3f), 0.0f, 0.0f}));
        }
        return true;
    }

    void buildOceanWorldB() {
        Rng rng(2027u);
        int towers = 0;
        // 1. Hero spires along the low-altitude section of the path.
        const float times[] = {41.2f, 43.5f, 45.8f, 48.1f, 50.4f, 52.6f, 54.9f};
        for (int ti = 0; ti < 7; ++ti) {
            float t = times[ti];
            int side = (ti % 2 == 0) ? 1 : -1;
            for (int attempt = 0; attempt < 18; ++attempt) {
                CamSample cs = pathB.sample(t);
                Vec3 fwd = cs.target - cs.pos;
                fwd.y = 0.0f;
                fwd = normalize(fwd);
                Vec3 perp{-fwd.z, 0.0f, fwd.x};
                float dist = rng.range(120.0f, 250.0f);
                float drift = rng.range(-70.0f, 90.0f);
                Vec3 baseW = cs.pos + perp * (static_cast<float>(side) * dist) + fwd * drift;
                Vec3 baseLocal = baseW - B_BASE;
                baseLocal.y = 0.0f;
                bool high = t > 52.0f;
                bool ok = addTowerB(baseLocal, rng, high ? 12.0f : 15.0f, high ? 24.0f : 31.0f,
                                    high ? 18.0f : 25.0f, high ? 42.0f : 60.0f, rng.rangeInt(2, 3));
                if (ok) { ++towers; break; }
                side = -side;
            }
        }

        // Colossus spires: a handful of skyline-setting giants farther off the rail.
        const float colossusTimes[] = {43.4f, 47.6f, 51.4f, 55.0f};
        for (int ci = 0; ci < 4; ++ci) {
            float t = colossusTimes[ci];
            int side = (ci % 2 == 0) ? -1 : 1;
            for (int attempt = 0; attempt < 20; ++attempt) {
                CamSample cs = pathB.sample(t);
                Vec3 fwd = cs.target - cs.pos;
                fwd.y = 0.0f;
                fwd = normalize(fwd);
                Vec3 perp{-fwd.z, 0.0f, fwd.x};
                float dist = rng.range(215.0f, 330.0f);
                float drift = rng.range(-90.0f, 70.0f);
                Vec3 baseW = cs.pos + perp * (static_cast<float>(side) * dist) + fwd * drift;
                Vec3 baseLocal = baseW - B_BASE;
                baseLocal.y = 0.0f;
                if (addTowerB(baseLocal, rng, rng.range(34.0f, 48.0f), rng.range(38.0f, 50.0f),
                              rng.range(74.0f, 92.0f), rng.range(98.0f, 122.0f), rng.rangeInt(2, 3))) {
                    ++towers;
                    break;
                }
                side = -side;
            }
        }

        // Fixed mega-spires that break the horizon and frame the portal approach.
        {
            struct Mega { float x, z, rockMin, rockMax, scaleMin, scaleMax; };
            const Mega megas[] = {
                {-360.0f, -900.0f, 42.0f, 52.0f, 100.0f, 128.0f},
                { 390.0f, -1060.0f, 40.0f, 48.0f, 88.0f, 110.0f},
                { 330.0f, -120.0f, 34.0f, 42.0f, 72.0f, 92.0f},
                {-400.0f, 260.0f, 36.0f, 46.0f, 80.0f, 100.0f},
            };
            for (int mi = 0; mi < 4; ++mi) {
                const Mega& m = megas[mi];
                for (int attempt = 0; attempt < 12; ++attempt) {
                    Vec3 base{m.x + rng.range(-18.0f, 18.0f), 0.0f, m.z + rng.range(-18.0f, 18.0f)};
                    if (addTowerB(base, rng, m.rockMin, m.rockMax, m.scaleMin, m.scaleMax, rng.rangeInt(2, 3))) {
                        ++towers;
                        break;
                    }
                }
            }
        }

        // 2. Skyline spires, sea stacks and a sparse handful of floating islands.
        int skyIslands = 0;
        for (int tries = 0; tries < 1200 && towers < 44 && crystalsB.size() < 420; ++tries) {
            Vec3 baseLocal{rng.range(-1500.0f, 1500.0f), 0.0f, rng.range(-2050.0f, 2550.0f)};
            float roll = rng.next();
            if (roll < 0.62f) {
                if (addTowerB(baseLocal, rng, rng.range(14.0f, 32.0f), rng.range(28.0f, 56.0f),
                              rng.range(20.0f, 34.0f), rng.range(36.0f, 72.0f), rng.rangeInt(1, 3))) {
                    ++towers;
                }
            } else if (roll < 0.76f) {
                // Standalone giant crystal cluster rising straight out of the sea.
                float sMax = rng.range(36.0f, 76.0f);
                float sMin = sMax * rng.range(0.45f, 0.68f);
                if (!pathClearBColumn(baseLocal, sMax * 2.5f, sMax * 1.34f, 30.0f)) continue;
                const Hue& hue = HUES_B[rng.rangeInt(0, 4)];
                Vec3 baseWorld = baseLocal + B_BASE;
                float rockScale = sMax * rng.range(0.25f, 0.38f);
                int variant = rng.rangeInt(0, 3);
                rocksB[variant].push_back(rockInstanceB(rng, baseWorld + Vec3{0.0f, rockScale * 0.05f, 0.0f}, rockScale, variant));
                crystalClusterB(baseWorld, sMin, sMax, rng.rangeInt(2, 4), rng, hue, sMax * 0.26f, -sMax * 0.35f);
            } else if (roll < 0.90f) {
                // Low basalt skerries.
                float radius = rng.range(9.0f, 26.0f);
                if (baseLocal.z > 2500.0f || baseLocal.z < -2400.0f) continue;
                Vec3 pos = baseLocal + B_BASE + Vec3{0.0f, radius * 0.16f, 0.0f};
                if (!pathClearB(pos, radius * 1.8f + 30.0f)) continue;
                int variant = rng.rangeInt(0, 3);
                rocksB[variant].push_back(rockInstanceB(rng, pos, radius, variant));
            } else {
                // Floating sky island; sparse so the horizon stays open.
                if (skyIslands >= 16) continue;
                float radius = rng.range(16.0f, 34.0f);
                Vec3 baseLocalF{rng.range(-900.0f, 900.0f), rng.range(200.0f, 520.0f), rng.range(-1100.0f, 2300.0f)};
                Vec3 pos = baseLocalF + B_BASE;
                if (!pathClearB(pos, radius * 2.2f + 95.0f)) continue;
                int variant = rng.rangeInt(0, 3);
                rocksB[variant].push_back(rockInstanceB(rng, pos, radius, variant));
                ++skyIslands;
                if (rng.next() < 0.55f) {
                    const Hue& hue = HUES_B[rng.rangeInt(0, 4)];
                    crystalClusterB(pos + Vec3{0.0f, radius * 0.40f, 0.0f}, radius * 0.22f, radius * 0.52f,
                                    rng.rangeInt(2, 3), rng, hue, radius * 0.22f, 0.0f);
                }
            }
        }

        // 3. Ceremonial spires flanking the portal.
        const Vec3 flank[] = {
            {-315.0f, 0.0f, -1510.0f}, {322.0f, 0.0f, -1555.0f},
            {-505.0f, 0.0f, -1705.0f}, {505.0f, 0.0f, -1630.0f},
        };
        for (int i = 0; i < 4; ++i) {
            for (int attempt = 0; attempt < 20; ++attempt) {
                Vec3 base = flank[i] + Vec3{rng.range(-26.0f, 26.0f), 0.0f, rng.range(-26.0f, 26.0f)};
                float scaleMax = (i < 2) ? rng.range(50.0f, 64.0f) : rng.range(64.0f, 84.0f);
                if (addTowerB(base, rng, 22.0f, 34.0f, scaleMax * 0.52f, scaleMax, rng.rangeInt(2, 3))) break;
            }
        }

        // 4. Small splash-zone rocks close to the flight line.
        int lowRocks = 0;
        for (int tries = 0; tries < 2000 && lowRocks < 12; ++tries) {
            float t = rng.range(40.0f, 55.5f);
            CamSample cs = pathB.sample(t);
            Vec3 fwd = cs.target - cs.pos;
            fwd.y = 0.0f;
            fwd = normalize(fwd);
            Vec3 perp{-fwd.z, 0.0f, fwd.x};
            int side = rng.next() < 0.5f ? -1 : 1;
            Vec3 pos = cs.pos + perp * (static_cast<float>(side) * rng.range(58.0f, 135.0f)) + fwd * rng.range(-60.0f, 60.0f);
            float radius = rng.range(5.0f, 14.0f);
            pos.y = radius * 0.15f;
            if (length(Vec3{pos.x, 0, pos.z} - Vec3{cs.pos.x, 0, cs.pos.z}) < 52.0f) continue;
            if (!pathClearB(pos, radius * 1.8f + 24.0f)) continue;
            Vec3 baseLocal = pos - B_BASE;
            if (std::sqrt((baseLocal.x - PORTAL_B_LOCAL.x) * (baseLocal.x - PORTAL_B_LOCAL.x) +
                          (baseLocal.z - PORTAL_B_LOCAL.z) * (baseLocal.z - PORTAL_B_LOCAL.z)) < 270.0f) continue;
            int variant = rng.rangeInt(0, 3);
            rocksB[variant].push_back(rockInstanceB(rng, pos, radius, variant));
            ++lowRocks;
        }
    }
};

} // namespace aether
