#include "pookoo/geometry.hpp"

#include <cmath>
#include <limits>

namespace pookoo {

namespace {
void pushQuad(Geometry& g, const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
              const Vec3& normal, const std::array<Vec2, 4>& uvs) {
    const uint32_t base = uint32_t(g.positions.size() / 3);
    const Vec3 verts[4] = {a, b, c, d};
    const Vec3 tangentDir = v3Normalize(b - a);
    for (int i = 0; i < 4; i++) {
        g.positions.insert(g.positions.end(), {verts[i].x, verts[i].y, verts[i].z});
        g.normals.insert(g.normals.end(), {normal.x, normal.y, normal.z});
        g.uvs.insert(g.uvs.end(), {uvs[i].x, uvs[i].y});
        g.tangents.insert(g.tangents.end(), {tangentDir.x, tangentDir.y, tangentDir.z, 1.0f});
    }
    g.indices.insert(g.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

void addCylinderCaps(Geometry& g, float rBottom, float yBottom, float /*r*/, float yTop, int seg, float rTop) {
    uint32_t base = uint32_t(g.positions.size() / 3);
    g.positions.insert(g.positions.end(), {0, yBottom, 0});
    g.normals.insert(g.normals.end(), {0, -1, 0});
    g.uvs.insert(g.uvs.end(), {0.5f, 0.5f});
    g.tangents.insert(g.tangents.end(), {1, 0, 0, 1});
    for (int j = 0; j <= seg; j++) {
        const float theta = (float(j) / float(seg)) * TAU;
        const float c = std::cos(theta), s = std::sin(theta);
        g.positions.insert(g.positions.end(), {rBottom * c, yBottom, rBottom * s});
        g.normals.insert(g.normals.end(), {0, -1, 0});
        g.uvs.insert(g.uvs.end(), {0.5f + c * 0.5f, 0.5f + s * 0.5f});
        g.tangents.insert(g.tangents.end(), {1, 0, 0, 1});
    }
    for (int j = 0; j < seg; j++) g.indices.insert(g.indices.end(), {base, base + 1 + j, base + 2 + j});

    base = uint32_t(g.positions.size() / 3);
    g.positions.insert(g.positions.end(), {0, yTop, 0});
    g.normals.insert(g.normals.end(), {0, 1, 0});
    g.uvs.insert(g.uvs.end(), {0.5f, 0.5f});
    g.tangents.insert(g.tangents.end(), {1, 0, 0, 1});
    for (int j = 0; j <= seg; j++) {
        const float theta = (float(j) / float(seg)) * TAU;
        const float c = std::cos(theta), s = std::sin(theta);
        g.positions.insert(g.positions.end(), {rTop * c, yTop, rTop * s});
        g.normals.insert(g.normals.end(), {0, 1, 0});
        g.uvs.insert(g.uvs.end(), {0.5f + c * 0.5f, 0.5f + s * 0.5f});
        g.tangents.insert(g.tangents.end(), {1, 0, 0, 1});
    }
    for (int j = 0; j < seg; j++) g.indices.insert(g.indices.end(), {base, base + 2 + j, base + 1 + j});
}
} // namespace

Bounds computeBounds(const Geometry& geo) {
    Bounds b;
    const auto& p = geo.positions;
    for (size_t i = 0; i + 2 < p.size(); i += 3) {
        for (int k = 0; k < 3; k++) {
            if (p[i + k] < b.min[k]) b.min[k] = p[i + k];
            if (p[i + k] > b.max[k]) b.max[k] = p[i + k];
        }
    }
    return b;
}

void computeBoundsInPlace(Geometry& geo) {
    geo.bounds = computeBounds(geo);
    geo.hasBounds = true;
}

Geometry finalizeGeometry(Geometry geo) {
    computeBoundsInPlace(geo);
    return geo;
}

Geometry invertGeometry(const Geometry& geo) {
    Geometry o;
    o.positions = geo.positions;
    o.normals.resize(geo.normals.size());
    for (size_t i = 0; i < geo.normals.size(); i++) o.normals[i] = -geo.normals[i];
    o.uvs = geo.uvs;
    o.tangents.resize(geo.tangents.size());
    for (size_t i = 0; i < geo.tangents.size(); i++) {
        o.tangents[i] = (i % 4 == 3) ? geo.tangents[i] : -geo.tangents[i];
    }
    for (size_t i = 0; i + 2 < geo.indices.size(); i += 3) {
        o.indices.push_back(geo.indices[i]);
        o.indices.push_back(geo.indices[i + 2]);
        o.indices.push_back(geo.indices[i + 1]);
    }
    return finalizeGeometry(std::move(o));
}

Geometry transformGeometry(const Geometry& geo, const Mat4& m) {
    const auto n3 = normalMatrix3(m);
    Geometry o;
    const size_t n = geo.positions.size() / 3;
    o.positions.resize(geo.positions.size());
    o.normals.resize(geo.normals.size());
    for (size_t i = 0; i < n; i++) {
        const Vec3 p = m4TransformPoint(m, {geo.positions[i * 3], geo.positions[i * 3 + 1], geo.positions[i * 3 + 2]});
        o.positions[i * 3] = p.x; o.positions[i * 3 + 1] = p.y; o.positions[i * 3 + 2] = p.z;
        const Vec3 nn = v3Normalize(m4TransformNormal(n3, {geo.normals[i * 3], geo.normals[i * 3 + 1], geo.normals[i * 3 + 2]}));
        o.normals[i * 3] = nn.x; o.normals[i * 3 + 1] = nn.y; o.normals[i * 3 + 2] = nn.z;
    }
    o.tangents.resize(geo.tangents.size());
    for (size_t i = 0; i + 3 < geo.tangents.size(); i += 4) {
        const Vec3 t = v3Normalize(m4TransformDir(m, {geo.tangents[i], geo.tangents[i + 1], geo.tangents[i + 2]}));
        o.tangents[i] = t.x; o.tangents[i + 1] = t.y; o.tangents[i + 2] = t.z; o.tangents[i + 3] = geo.tangents[i + 3];
    }
    o.uvs = geo.uvs;
    o.indices = geo.indices;
    return finalizeGeometry(std::move(o));
}

Geometry boxGeometry(float width, float height, float depth) {
    Geometry g;
    const float hx = width / 2.0f, hy = height / 2.0f, hz = depth / 2.0f;
    auto face = [&](const Vec3& center, const Vec3& u, const Vec3& v) {
        const Vec3 n = v3Normalize(v3Cross(u, v));
        const Vec3 p00 = center - v3Scale(u, 0.5f) - v3Scale(v, 0.5f);
        const Vec3 p10 = center - v3Scale(v, 0.5f) + v3Scale(u, 0.5f);
        const Vec3 p11 = center + v3Scale(v, 0.5f) + v3Scale(u, 0.5f);
        const Vec3 p01 = center - v3Scale(u, 0.5f) + v3Scale(v, 0.5f);
        pushQuad(g, p00, p10, p11, p01, n, {{{0, 0}, {1, 0}, {1, 1}, {0, 1}}});
    };
    face({hx, 0, 0}, {0, 0, -depth}, {0, height, 0});
    face({-hx, 0, 0}, {0, 0, depth}, {0, height, 0});
    face({0, hy, 0}, {width, 0, 0}, {0, 0, -depth});
    face({0, -hy, 0}, {width, 0, 0}, {0, 0, depth});
    face({0, 0, hz}, {width, 0, 0}, {0, height, 0});
    face({0, 0, -hz}, {-width, 0, 0}, {0, height, 0});
    return finalizeGeometry(std::move(g));
}

Geometry quadGeometry(const Vec3& center, const Vec3& u, const Vec3& v, const std::array<Vec2, 4>* uvs) {
    Geometry g;
    const Vec3 n = v3Normalize(v3Cross(u, v));
    const Vec3 p00 = center - v3Scale(u, 0.5f) - v3Scale(v, 0.5f);
    const Vec3 p10 = center - v3Scale(v, 0.5f) + v3Scale(u, 0.5f);
    const Vec3 p11 = center + v3Scale(v, 0.5f) + v3Scale(u, 0.5f);
    const Vec3 p01 = center - v3Scale(u, 0.5f) + v3Scale(v, 0.5f);
    const std::array<Vec2, 4> defaultUvs = {{{0, 1}, {1, 1}, {1, 0}, {0, 0}}};
    pushQuad(g, p00, p10, p11, p01, n, uvs ? *uvs : defaultUvs);
    return finalizeGeometry(std::move(g));
}

Geometry latheGeometry(const std::vector<Vec2>& profile, int radialSegments, bool vArc) {
    Geometry g;
    const int seg = radialSegments;
    const int rings = int(profile.size());
    std::vector<float> vCoords(rings, 0.0f);
    if (vArc) {
        float acc = 0.0f;
        for (int i = 1; i < rings; i++) {
            acc += std::hypot(profile[i].x - profile[i - 1].x, profile[i].y - profile[i - 1].y);
            vCoords[i] = acc;
        }
        if (acc > 0.0f) for (float& v : vCoords) v /= acc;
    } else {
        for (int i = 0; i < rings; i++) vCoords[i] = rings > 1 ? float(i) / float(rings - 1) : 0.0f;
    }
    std::vector<Vec2> normals(rings);
    for (int i = 0; i < rings; i++) {
        const Vec2& prev = profile[std::max(0, i - 1)];
        const Vec2& next = profile[std::min(rings - 1, i + 1)];
        float dr = next.x - prev.x, dy = next.y - prev.y;
        const float l = std::hypot(dr, dy);
        if (l > 0.0f) { dr /= l; dy /= l; }
        normals[i] = {dy, -dr};
    }
    for (int i = 0; i < rings; i++) {
        for (int j = 0; j <= seg; j++) {
            const float theta = (float(j) / float(seg)) * TAU;
            const float c = std::cos(theta), s = std::sin(theta);
            g.positions.insert(g.positions.end(), {profile[i].x * c, profile[i].y, profile[i].x * s});
            g.normals.insert(g.normals.end(), {normals[i].x * c, normals[i].y, normals[i].x * s});
            g.uvs.insert(g.uvs.end(), {float(j) / float(seg), vCoords[i]});
            g.tangents.insert(g.tangents.end(), {-s, 0, c, 1});
        }
    }
    const int stride = seg + 1;
    for (int i = 0; i < rings - 1; i++) {
        for (int j = 0; j < seg; j++) {
            const uint32_t a = uint32_t(i * stride + j), b = uint32_t((i + 1) * stride + j);
            const uint32_t c = uint32_t(i * stride + j + 1), d = uint32_t((i + 1) * stride + j + 1);
            g.indices.insert(g.indices.end(), {a, b, c, b, d, c});
        }
    }
    return finalizeGeometry(std::move(g));
}

Geometry cylinderGeometry(float radiusBottom, float radiusTop, float height, int radialSegments, bool caps) {
    if (std::abs(radiusBottom - radiusTop) < 1e-6f) {
        Geometry g;
        const int seg = radialSegments;
        for (int i = 0; i < 2; i++) {
            const float y = (i == 0 ? -0.5f : 0.5f) * height;
            for (int j = 0; j <= seg; j++) {
                const float theta = (float(j) / float(seg)) * TAU;
                const float c = std::cos(theta), s = std::sin(theta);
                g.positions.insert(g.positions.end(), {radiusBottom * c, y, radiusBottom * s});
                g.normals.insert(g.normals.end(), {c, 0, s});
                g.uvs.insert(g.uvs.end(), {float(j) / float(seg), float(i)});
                g.tangents.insert(g.tangents.end(), {-s, 0, c, 1});
            }
        }
        const int stride = seg + 1;
        for (int j = 0; j < seg; j++) {
            const uint32_t a = uint32_t(j), b = uint32_t(stride + j), c = uint32_t(j + 1), d = uint32_t(stride + j + 1);
            g.indices.insert(g.indices.end(), {a, b, c, b, d, c});
        }
        if (caps) addCylinderCaps(g, radiusBottom, -height / 2, radiusBottom, height / 2, seg, radiusTop);
        return finalizeGeometry(std::move(g));
    }
    Geometry raw = latheGeometry({{radiusBottom, -height / 2}, {radiusTop, height / 2}}, radialSegments, false);
    if (caps) {
        addCylinderCaps(raw, radiusBottom, -height / 2, radiusBottom, height / 2, radialSegments, radiusTop);
        return finalizeGeometry(std::move(raw));
    }
    return raw;
}

Geometry sphereGeometry(float radius, int radialSegments, int rings) {
    std::vector<Vec2> profile;
    profile.reserve(rings + 1);
    for (int i = 0; i <= rings; i++) {
        const float phi = PI * (1.0f - float(i) / float(rings));
        profile.push_back({std::max(1e-4f, std::sin(phi) * radius), -std::cos(phi) * radius});
    }
    // latheGeometry expects a bottom-to-top profile for outward winding and
    // normals. A sphere profile is naturally written top-to-bottom so its V
    // coordinate runs north to south, which leaves the surface inside-out;
    // invert the finished sphere instead of reversing the profile (that would
    // flip every planet texture upside down).
    return invertGeometry(latheGeometry(profile, radialSegments, false));
}

Geometry curvedDecalGeometry(float radius, float centerAngle, float angularWidth,
                             float yBottom, float yTop, int segments, float offset) {
    Geometry g;
    const float start = centerAngle - angularWidth / 2;
    const float r = radius + offset;
    for (int j = 0; j <= segments; j++) {
        const float t = float(j) / float(segments);
        const float theta = start + t * angularWidth;
        const float c = std::cos(theta), s = std::sin(theta);
        for (int k = 0; k < 2; k++) {
            const float y = k == 0 ? yBottom : yTop;
            g.positions.insert(g.positions.end(), {r * c, y, r * s});
            g.normals.insert(g.normals.end(), {c, 0, s});
            g.uvs.insert(g.uvs.end(), {1 - t, k == 0 ? 1.0f : 0.0f});
            g.tangents.insert(g.tangents.end(), {s, 0, -c, 1});
        }
    }
    for (int j = 0; j < segments; j++) {
        const uint32_t a = uint32_t(j * 2), b = uint32_t((j + 1) * 2);
        g.indices.insert(g.indices.end(), {a, a + 1, b, b, a + 1, b + 1});
    }
    return finalizeGeometry(std::move(g));
}

Geometry tubeGeometry(const std::vector<Vec3>& points, float radius, int radialSegments, bool closed) {
    Geometry g;
    const int n = int(points.size());
    if (n < 2) return g;
    std::vector<Vec3> tangents(n);
    for (int i = 0; i < n; i++) {
        const Vec3& a = points[std::max(0, i - 1)];
        const Vec3& b = points[std::min(n - 1, i + 1)];
        tangents[i] = v3Normalize(b - a);
    }
    Vec3 normal = v3Cross(tangents[0], std::abs(tangents[0].y) > 0.9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0});
    if (v3Len(normal) < 1e-5f) normal = v3Cross(tangents[0], {0, 0, 1});
    normal = v3Normalize(normal);
    const int ringCount = closed ? n + 1 : n;
    for (int i = 0; i < ringCount; i++) {
        const int idx = i % n;
        const Vec3& t = tangents[idx];
        normal = normal - v3Scale(t, v3Dot(normal, t));
        if (v3Len(normal) < 1e-5f) normal = v3Cross(t, {0, 0, 1});
        normal = v3Normalize(normal);
        const Vec3 binormal = v3Normalize(v3Cross(t, normal));
        const Vec3& p = points[idx];
        for (int j = 0; j <= radialSegments; j++) {
            const float theta = (float(j) / float(radialSegments)) * TAU;
            const float c = std::cos(theta), s = std::sin(theta);
            const Vec3 dir = v3Add(v3Scale(normal, c), v3Scale(binormal, s));
            g.positions.insert(g.positions.end(), {p.x + dir.x * radius, p.y + dir.y * radius, p.z + dir.z * radius});
            g.normals.insert(g.normals.end(), {dir.x, dir.y, dir.z});
            g.uvs.insert(g.uvs.end(), {float(j) / float(radialSegments), float(i) / float(std::max(1, ringCount - 1))});
            g.tangents.insert(g.tangents.end(), {-s, 0, 0, 1});
        }
    }
    const int stride = radialSegments + 1;
    const int cells = closed ? n : n - 1;
    for (int i = 0; i < cells; i++) {
        for (int j = 0; j < radialSegments; j++) {
            const uint32_t a = uint32_t(i * stride + j), b = uint32_t(i * stride + j + 1);
            const uint32_t c = uint32_t((i + 1) * stride + j), d = uint32_t((i + 1) * stride + j + 1);
            g.indices.insert(g.indices.end(), {a, b, c, c, b, d});
        }
    }
    return finalizeGeometry(std::move(g));
}

Geometry planeGeometry(float width, float depth, int segX, int segZ) {
    Geometry g;
    for (int z = 0; z <= segZ; z++) {
        for (int x = 0; x <= segX; x++) {
            const float u = float(x) / float(segX), w = float(z) / float(segZ);
            g.positions.insert(g.positions.end(), {(u - 0.5f) * width, 0, (w - 0.5f) * depth});
            g.normals.insert(g.normals.end(), {0, 1, 0});
            g.uvs.insert(g.uvs.end(), {u, w});
            g.tangents.insert(g.tangents.end(), {1, 0, 0, 1});
        }
    }
    const int stride = segX + 1;
    for (int z = 0; z < segZ; z++) {
        for (int x = 0; x < segX; x++) {
            const uint32_t a = uint32_t(z * stride + x), b = uint32_t((z + 1) * stride + x);
            const uint32_t c = uint32_t(z * stride + x + 1), d = uint32_t((z + 1) * stride + x + 1);
            g.indices.insert(g.indices.end(), {a, b, d, a, d, c});
        }
    }
    return finalizeGeometry(std::move(g));
}

BeamInfo beamMatrix(const Vec3& a, const Vec3& b, float pad) {
    BeamInfo info;
    const Vec3 mid = v3Scale(a + b, 0.5f);
    const Vec3 y = v3Normalize(b - a);
    const Vec3 ref = std::abs(y.y) > 0.92f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
    const Vec3 x = v3Normalize(v3Cross(y, ref));
    const Vec3 z = v3Normalize(v3Cross(x, y));
    info.xAxis = x; info.yAxis = y; info.zAxis = z;
    info.length = v3Dist(a, b) * pad;
    info.matrix = {{
        x.x, x.y, x.z, 0,
        y.x, y.y, y.z, 0,
        z.x, z.y, z.z, 0,
        mid.x, mid.y, mid.z, 1,
    }};
    return info;
}

BeamInfo cylinderBetweenMatrix(const Vec3& a, const Vec3& b, float pad) {
    BeamInfo info = beamMatrix(a, b, pad);
    return info;
}

MeshBuilder::MeshBuilder(const std::string& n) : name(n) {}

static bool isIdentityMatrix(const Mat4& m) {
    return m[0] == 1 && m[5] == 1 && m[10] == 1 && m[12] == 0 && m[13] == 0 && m[14] == 0 &&
           m[1] == 0 && m[2] == 0 && m[4] == 0 && m[6] == 0 && m[8] == 0 && m[9] == 0 &&
           m[3] == 0 && m[7] == 0 && m[11] == 0 && m[15] == 1;
}

MeshBuilder& MeshBuilder::add(const Geometry& geo, const Mat4& matrix) {
    const uint32_t base = uint32_t(vertexCount);
    if (isIdentityMatrix(matrix)) {
        positions.insert(positions.end(), geo.positions.begin(), geo.positions.end());
        normals.insert(normals.end(), geo.normals.begin(), geo.normals.end());
        uvs.insert(uvs.end(), geo.uvs.begin(), geo.uvs.end());
        tangents.insert(tangents.end(), geo.tangents.begin(), geo.tangents.end());
    } else {
        const auto n3 = normalMatrix3(matrix);
        const size_t count = geo.positions.size() / 3;
        for (size_t i = 0; i < count; i++) {
            const Vec3 p = m4TransformPoint(matrix, {geo.positions[i * 3], geo.positions[i * 3 + 1], geo.positions[i * 3 + 2]});
            positions.insert(positions.end(), {p.x, p.y, p.z});
            const Vec3 n = v3Normalize(m4TransformNormal(n3, {geo.normals[i * 3], geo.normals[i * 3 + 1], geo.normals[i * 3 + 2]}));
            normals.insert(normals.end(), {n.x, n.y, n.z});
            const Vec3 t = v3Normalize(m4TransformDir(matrix, {geo.tangents[i * 4], geo.tangents[i * 4 + 1], geo.tangents[i * 4 + 2]}));
            tangents.insert(tangents.end(), {t.x, t.y, t.z, geo.tangents[i * 4 + 3]});
        }
        uvs.insert(uvs.end(), geo.uvs.begin(), geo.uvs.end());
    }
    for (uint32_t idx : geo.indices) indices.push_back(base + idx);
    vertexCount += geo.positions.size() / 3;
    return *this;
}

MeshBuilder& MeshBuilder::addBox(float width, float height, float depth, const Mat4& matrix) {
    return add(boxGeometry(width, height, depth), matrix);
}

MeshBuilder& MeshBuilder::addCylinder(float radiusBottom, float radiusTop, float height, int segments,
                                      const Mat4& matrix, bool caps) {
    return add(cylinderGeometry(radiusBottom, radiusTop, height, segments, caps), matrix);
}

MeshBuilder& MeshBuilder::addSphere(float radius, int segments, int rings, const Mat4& matrix) {
    return add(sphereGeometry(radius, segments, rings), matrix);
}

MeshBuilder& MeshBuilder::addLathe(const std::vector<Vec2>& profile, int segments, const Mat4& matrix, bool vArc) {
    return add(latheGeometry(profile, segments, vArc), matrix);
}

MeshBuilder& MeshBuilder::addTube(const std::vector<Vec3>& points, float radius, int radialSegments, bool closed) {
    return add(tubeGeometry(points, radius, radialSegments, closed));
}

MeshBuilder& MeshBuilder::addBeam(const Vec3& a, const Vec3& b, float width, float depth, float pad) {
    if (depth < 0) depth = width;
    const BeamInfo info = beamMatrix(a, b, pad);
    return add(boxGeometry(width, info.length, depth), info.matrix);
}

MeshBuilder& MeshBuilder::addStrut(const Vec3& a, const Vec3& b, float radius, int radialSegments) {
    const BeamInfo info = cylinderBetweenMatrix(a, b, 1.0f);
    return add(cylinderGeometry(radius, radius, info.length, radialSegments), info.matrix);
}

Geometry MeshBuilder::build() const {
    Geometry geo;
    geo.positions = positions;
    geo.normals = normals;
    geo.uvs = uvs;
    geo.tangents = tangents;
    geo.indices = indices;
    return finalizeGeometry(std::move(geo));
}

std::vector<Vec3> catenary(const Vec3& a, const Vec3& b, float sag, int count) {
    std::vector<Vec3> pts;
    pts.reserve(count + 1);
    for (int i = 0; i <= count; i++) {
        const float t = float(i) / float(count);
        Vec3 p = v3Lerp(a, b, t);
        p.y -= std::sin(PI * t) * sag;
        pts.push_back(p);
    }
    return pts;
}

std::vector<Vec3> arcPoints(float centerX, float centerZ, float radius, float a0, float a1, float y, int count) {
    std::vector<Vec3> pts;
    pts.reserve(count + 1);
    for (int i = 0; i <= count; i++) {
        const float t = float(i) / float(count);
        const float a = a0 + (a1 - a0) * t;
        pts.push_back({centerX + std::cos(a) * radius, y, centerZ + std::sin(a) * radius});
    }
    return pts;
}

} // namespace pookoo
