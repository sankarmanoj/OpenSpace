// Pookoo C++ — procedural geometry primitives and a merging mesh builder.
#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "pookoo/math.hpp"

namespace pookoo {

struct Bounds {
    Vec3 min{std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()};
    Vec3 max{-std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
};

struct Geometry {
    std::vector<float> positions;
    std::vector<float> normals;
    std::vector<float> uvs;
    std::vector<float> tangents;
    std::vector<uint32_t> indices;
    Bounds bounds;
    bool hasBounds = false;
};

Bounds computeBounds(const Geometry& geo);
void computeBoundsInPlace(Geometry& geo);
Geometry finalizeGeometry(Geometry geo);
Geometry invertGeometry(const Geometry& geo);
Geometry transformGeometry(const Geometry& geo, const Mat4& m);

Geometry boxGeometry(float width = 1, float height = 1, float depth = 1);
Geometry quadGeometry(const Vec3& center, const Vec3& u, const Vec3& v,
                      const std::array<Vec2, 4>* uvs = nullptr);
Geometry latheGeometry(const std::vector<Vec2>& profile, int radialSegments = 48, bool vArc = false);
Geometry cylinderGeometry(float radiusBottom, float radiusTop, float height, int radialSegments = 24, bool caps = true);
Geometry sphereGeometry(float radius = 1, int radialSegments = 32, int rings = 20);
Geometry curvedDecalGeometry(float radius, float centerAngle, float angularWidth,
                             float yBottom, float yTop, int segments = 24, float offset = 0.02f);
Geometry tubeGeometry(const std::vector<Vec3>& points, float radius, int radialSegments = 10, bool closed = false);
Geometry planeGeometry(float width, float depth, int segX = 1, int segZ = 1);

struct BeamInfo {
    Mat4 matrix = m4Identity();
    float length = 0.0f;
    Vec3 xAxis, yAxis, zAxis;
};

/** Rounded beam matrix: local Y spans from a to b. */
BeamInfo beamMatrix(const Vec3& a, const Vec3& b, float pad = 1.0f);
BeamInfo cylinderBetweenMatrix(const Vec3& a, const Vec3& b, float pad = 1.0f);

/** Accumulates primitives under one material. */
class MeshBuilder {
public:
    explicit MeshBuilder(const std::string& name = "mesh");

    std::string name;
    std::vector<float> positions;
    std::vector<float> normals;
    std::vector<float> uvs;
    std::vector<float> tangents;
    std::vector<uint32_t> indices;
    size_t vertexCount = 0;

    float triangleCount() const { return float(indices.size()) / 3.0f; }

    MeshBuilder& add(const Geometry& geo, const Mat4& matrix = m4Identity());
    MeshBuilder& addBox(float width, float height, float depth, const Mat4& matrix = m4Identity());
    MeshBuilder& addCylinder(float radiusBottom, float radiusTop, float height, int segments,
                             const Mat4& matrix = m4Identity(), bool caps = true);
    MeshBuilder& addSphere(float radius, int segments = 32, int rings = 20, const Mat4& matrix = m4Identity());
    MeshBuilder& addLathe(const std::vector<Vec2>& profile, int segments, const Mat4& matrix = m4Identity(), bool vArc = false);
    MeshBuilder& addTube(const std::vector<Vec3>& points, float radius, int radialSegments = 10, bool closed = false);
    MeshBuilder& addBeam(const Vec3& a, const Vec3& b, float width, float depth = -1.0f, float pad = 1.0f);
    MeshBuilder& addStrut(const Vec3& a, const Vec3& b, float radius, int radialSegments = 8);
    MeshBuilder& addDecal(const Geometry& geo) { return add(geo); }

    Geometry build() const;
};

/** Catmull-Rom interpolation for smooth hoses and launch tower cables. */
std::vector<Vec3> catenary(const Vec3& a, const Vec3& b, float sag = 1.0f, int count = 24);
std::vector<Vec3> arcPoints(float centerX, float centerZ, float radius, float a0, float a1, float y, int count = 64);

} // namespace pookoo
