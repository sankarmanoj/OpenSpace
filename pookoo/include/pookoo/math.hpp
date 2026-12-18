// Pookoo C++ — compact linear algebra, colour and noise helpers.
// Matrices are column-major, matching WGSL's mat4x4<f32> layout.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace pookoo {

constexpr float PI = 3.14159265358979323846f;
constexpr float TAU = 6.28318530717958647692f;
constexpr float DEG = PI / 180.0f;

inline float clampf(float v, float lo, float hi) { return std::min(hi, std::max(lo, v)); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float saturate(float v) { return clampf(v, 0.0f, 1.0f); }
inline float smoothstepf(float a, float b, float x) {
    const float t = saturate((x - a) / (b - a));
    return t * t * (3.0f - 2.0f * t);
}
inline float fractf(float x) { return x - std::floor(x); }

// ---------------------------------------------------------------------------
// Vectors
// ---------------------------------------------------------------------------

struct Vec2 {
    float x = 0.0f, y = 0.0f;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}
    float& operator[](int i) { return i == 0 ? x : y; }
    const float& operator[](int i) const { return i == 0 ? x : y; }
};

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    float& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }
    const float& operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
    Vec3 operator+(const Vec3& b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec3 operator-(const Vec3& b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
};

struct Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    Vec4() = default;
    Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    Vec4(const Vec3& v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    float& operator[](int i) { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
    const float& operator[](int i) const { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
};

inline Vec3 v3(float x, float y, float z) { return {x, y, z}; }
inline Vec3 v3Add(const Vec3& a, const Vec3& b) { return a + b; }
inline Vec3 v3Sub(const Vec3& a, const Vec3& b) { return a - b; }
inline Vec3 v3Mul(const Vec3& a, const Vec3& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline Vec3 v3Scale(const Vec3& a, float s) { return a * s; }
inline Vec3 v3AddScaled(const Vec3& a, const Vec3& b, float s) { return {a.x + b.x * s, a.y + b.y * s, a.z + b.z * s}; }
inline Vec3 v3Neg(const Vec3& a) { return -a; }
inline float v3Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 v3Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float v3Len(const Vec3& a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
inline float v3Dist(const Vec3& a, const Vec3& b) { return v3Len(a - b); }
inline Vec3 v3Normalize(const Vec3& a) {
    const float l = v3Len(a);
    if (l == 0.0f) return {0, 0, 0};
    return {a.x / l, a.y / l, a.z / l};
}
inline Vec3 v3Lerp(const Vec3& a, const Vec3& b, float t) {
    return {lerpf(a.x, b.x, t), lerpf(a.y, b.y, t), lerpf(a.z, b.z, t)};
}
inline Vec3 v3WithY(const Vec3& a, float y) { return {a.x, y, a.z}; }

// ---------------------------------------------------------------------------
// Quaternions ([x, y, z, w])
// ---------------------------------------------------------------------------

struct Quat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    Quat() = default;
    Quat(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    float& operator[](int i) { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
    const float& operator[](int i) const { return i == 0 ? x : (i == 1 ? y : (i == 2 ? z : w)); }
};

inline Quat quatIdentity() { return {0, 0, 0, 1}; }
inline Quat quatNormalize(const Quat& q) {
    const float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (l == 0.0f) return {0, 0, 0, 1};
    return {q.x / l, q.y / l, q.z / l, q.w / l};
}
inline Quat quatConjugate(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }
inline Quat quatMultiply(const Quat& a, const Quat& b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}
inline Quat quatFromAxisAngle(const Vec3& axis, float angle) {
    const float l = v3Len(axis);
    const float inv = l == 0.0f ? 1.0f : 1.0f / l;
    const float s = std::sin(angle * 0.5f) * inv;
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(angle * 0.5f)};
}
inline Vec3 quatRotate(const Quat& q, const Vec3& v) {
    const float tx = 2.0f * (q.y * v.z - q.z * v.y);
    const float ty = 2.0f * (q.z * v.x - q.x * v.z);
    const float tz = 2.0f * (q.x * v.y - q.y * v.x);
    return {
        v.x + q.w * tx + (q.y * tz - q.z * ty),
        v.y + q.w * ty + (q.z * tx - q.x * tz),
        v.z + q.w * tz + (q.x * ty - q.y * tx),
    };
}

// ---------------------------------------------------------------------------
// mat4 (column-major)
// ---------------------------------------------------------------------------

struct Mat4 {
    std::array<float, 16> m{};
    float& operator[](int i) { return m[i]; }
    const float& operator[](int i) const { return m[i]; }
    const float* data() const { return m.data(); }
    float* data() { return m.data(); }
};

inline Mat4 m4Identity() {
    Mat4 o;
    o.m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    return o;
}

inline Mat4 m4FromBasis(const Vec3& xAxis, const Vec3& yAxis, const Vec3& zAxis, const Vec3& origin) {
    Mat4 o;
    o.m = {
        xAxis.x, xAxis.y, xAxis.z, 0,
        yAxis.x, yAxis.y, yAxis.z, 0,
        zAxis.x, zAxis.y, zAxis.z, 0,
        origin.x, origin.y, origin.z, 1,
    };
    return o;
}

inline Mat4 m4Multiply(const Mat4& a, const Mat4& b) {
    Mat4 o;
    for (int c = 0; c < 4; c++) {
        const float b0 = b.m[c * 4], b1 = b.m[c * 4 + 1], b2 = b.m[c * 4 + 2], b3 = b.m[c * 4 + 3];
        o.m[c * 4] = a.m[0] * b0 + a.m[4] * b1 + a.m[8] * b2 + a.m[12] * b3;
        o.m[c * 4 + 1] = a.m[1] * b0 + a.m[5] * b1 + a.m[9] * b2 + a.m[13] * b3;
        o.m[c * 4 + 2] = a.m[2] * b0 + a.m[6] * b1 + a.m[10] * b2 + a.m[14] * b3;
        o.m[c * 4 + 3] = a.m[3] * b0 + a.m[7] * b1 + a.m[11] * b2 + a.m[15] * b3;
    }
    return o;
}

template <typename... Rest>
inline Mat4 m4Mul(const Mat4& first, const Rest&... rest) {
    Mat4 r = first;
    ((r = m4Multiply(r, rest)), ...);
    return r;
}

inline Mat4 m4Translation(float x, float y, float z) {
    Mat4 o = m4Identity();
    o.m[12] = x; o.m[13] = y; o.m[14] = z;
    return o;
}

inline Mat4 m4Scaling(float x, float y, float z) {
    Mat4 o = m4Identity();
    o.m[0] = x; o.m[5] = y; o.m[10] = z;
    return o;
}

inline Mat4 m4RotationX(float a) {
    const float c = std::cos(a), s = std::sin(a);
    Mat4 o = m4Identity();
    o.m[5] = c; o.m[6] = s; o.m[9] = -s; o.m[10] = c;
    return o;
}

inline Mat4 m4RotationY(float a) {
    const float c = std::cos(a), s = std::sin(a);
    Mat4 o = m4Identity();
    o.m[0] = c; o.m[2] = -s; o.m[8] = s; o.m[10] = c;
    return o;
}

inline Mat4 m4RotationZ(float a) {
    const float c = std::cos(a), s = std::sin(a);
    Mat4 o = m4Identity();
    o.m[0] = c; o.m[1] = s; o.m[4] = -s; o.m[5] = c;
    return o;
}

inline Mat4 m4FromQuat(const Quat& qIn) {
    const Quat q = quatNormalize(qIn);
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    const float xx = x * x, yy = y * y, zz = z * z;
    const float xy = x * y, xz = x * z, yz = y * z;
    const float wx = w * x, wy = w * y, wz = w * z;
    Mat4 o;
    o.m = {
        1 - 2 * (yy + zz), 2 * (xy + wz), 2 * (xz - wy), 0,
        2 * (xy - wz), 1 - 2 * (xx + zz), 2 * (yz + wx), 0,
        2 * (xz + wy), 2 * (yz - wx), 1 - 2 * (xx + yy), 0,
        0, 0, 0, 1,
    };
    return o;
}

inline Vec3 m4TransformPoint(const Mat4& m, const Vec3& p) {
    const float x = p.x, y = p.y, z = p.z;
    const float w = m.m[3] * x + m.m[7] * y + m.m[11] * z + m.m[15];
    const float iw = w == 0.0f ? 1.0f : 1.0f / w;
    return {
        (m.m[0] * x + m.m[4] * y + m.m[8] * z + m.m[12]) * iw,
        (m.m[1] * x + m.m[5] * y + m.m[9] * z + m.m[13]) * iw,
        (m.m[2] * x + m.m[6] * y + m.m[10] * z + m.m[14]) * iw,
    };
}

inline Vec3 m4TransformDir(const Mat4& m, const Vec3& p) {
    return {
        m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z,
        m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z,
        m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z,
    };
}

inline Mat4 m4Invert(const Mat4& mIn) {
    const float a00 = mIn.m[0], a01 = mIn.m[1], a02 = mIn.m[2], a03 = mIn.m[3];
    const float a10 = mIn.m[4], a11 = mIn.m[5], a12 = mIn.m[6], a13 = mIn.m[7];
    const float a20 = mIn.m[8], a21 = mIn.m[9], a22 = mIn.m[10], a23 = mIn.m[11];
    const float a30 = mIn.m[12], a31 = mIn.m[13], a32 = mIn.m[14], a33 = mIn.m[15];
    const float b00 = a00 * a11 - a01 * a10;
    const float b01 = a00 * a12 - a02 * a10;
    const float b02 = a00 * a13 - a03 * a10;
    const float b03 = a01 * a12 - a02 * a11;
    const float b04 = a01 * a13 - a03 * a11;
    const float b05 = a02 * a13 - a03 * a12;
    const float b06 = a20 * a31 - a21 * a30;
    const float b07 = a20 * a32 - a22 * a30;
    const float b08 = a20 * a33 - a23 * a30;
    const float b09 = a21 * a32 - a22 * a31;
    const float b10 = a21 * a33 - a23 * a31;
    const float b11 = a22 * a33 - a23 * a32;
    float det = b00 * b11 - b01 * b10 + b02 * b09 + b03 * b08 - b04 * b07 + b05 * b06;
    if (det == 0.0f) return m4Identity();
    det = 1.0f / det;
    Mat4 o;
    o.m = {
        (a11 * b11 - a12 * b10 + a13 * b09) * det,
        (a02 * b10 - a01 * b11 - a03 * b09) * det,
        (a31 * b05 - a32 * b04 + a33 * b03) * det,
        (a22 * b04 - a21 * b05 - a23 * b03) * det,
        (a12 * b08 - a10 * b11 - a13 * b07) * det,
        (a00 * b11 - a02 * b08 + a03 * b07) * det,
        (a32 * b02 - a30 * b05 - a33 * b01) * det,
        (a20 * b05 - a22 * b02 + a23 * b01) * det,
        (a10 * b10 - a11 * b08 + a13 * b06) * det,
        (a01 * b08 - a00 * b10 - a03 * b06) * det,
        (a30 * b04 - a31 * b02 + a33 * b00) * det,
        (a21 * b02 - a20 * b04 - a23 * b00) * det,
        (a11 * b07 - a10 * b09 - a12 * b06) * det,
        (a00 * b09 - a01 * b07 + a02 * b06) * det,
        (a31 * b01 - a30 * b03 - a32 * b00) * det,
        (a20 * b03 - a21 * b01 + a22 * b00) * det,
    };
    return o;
}

inline Mat4 m4Transpose(const Mat4& m) {
    Mat4 o;
    o.m = {
        m.m[0], m.m[4], m.m[8], m.m[12],
        m.m[1], m.m[5], m.m[9], m.m[13],
        m.m[2], m.m[6], m.m[10], m.m[14],
        m.m[3], m.m[7], m.m[11], m.m[15],
    };
    return o;
}

/** Row-major 3x3 inverse-transpose of the upper-left corner. */
inline std::array<float, 9> normalMatrix3(const Mat4& m) {
    const float a00 = m.m[0], a01 = m.m[4], a02 = m.m[8];
    const float a10 = m.m[1], a11 = m.m[5], a12 = m.m[9];
    const float a20 = m.m[2], a21 = m.m[6], a22 = m.m[10];
    const float b01 = a22 * a11 - a12 * a21;
    const float b11 = -a22 * a10 + a12 * a20;
    const float b21 = a21 * a10 - a11 * a20;
    float det = a00 * b01 + a01 * b11 + a02 * b21;
    if (det == 0.0f) return {1, 0, 0, 0, 1, 0, 0, 0, 1};
    det = 1.0f / det;
    const float inv00 = b01 * det;
    const float inv01 = (-a22 * a01 + a02 * a21) * det;
    const float inv02 = (a12 * a01 - a02 * a11) * det;
    const float inv10 = b11 * det;
    const float inv11 = (a22 * a00 - a02 * a20) * det;
    const float inv12 = (-a12 * a00 + a02 * a10) * det;
    const float inv20 = b21 * det;
    const float inv21 = (-a21 * a00 + a01 * a20) * det;
    const float inv22 = (a11 * a00 - a01 * a10) * det;
    return {inv00, inv10, inv20, inv01, inv11, inv21, inv02, inv12, inv22};
}

inline std::array<float, 12> m4NormalMatrixPadded(const Mat4& m) {
    const auto n = normalMatrix3(m);
    return {n[0], n[3], n[6], 0, n[1], n[4], n[7], 0, n[2], n[5], n[8], 0};
}

inline Vec3 m4TransformNormal(const std::array<float, 9>& n3, const Vec3& v) {
    return {
        n3[0] * v.x + n3[1] * v.y + n3[2] * v.z,
        n3[3] * v.x + n3[4] * v.y + n3[5] * v.z,
        n3[6] * v.x + n3[7] * v.y + n3[8] * v.z,
    };
}

inline Mat4 m4Perspective(float fovY, float aspect, float near, float far) {
    const float f = 1.0f / std::tan(fovY / 2.0f);
    const float nf = 1.0f / (near - far);
    Mat4 o;
    o.m = {
        f / aspect, 0, 0, 0,
        0, f, 0, 0,
        0, 0, far * nf, -1,
        0, 0, far * near * nf, 0,
    };
    return o;
}

inline Mat4 m4Ortho(float left, float right, float bottom, float top, float near, float far) {
    const float lr = 1.0f / (left - right);
    const float bt = 1.0f / (bottom - top);
    const float nf = 1.0f / (near - far);
    Mat4 o;
    o.m = {
        -2 * lr, 0, 0, 0,
        0, -2 * bt, 0, 0,
        0, 0, nf, 0,
        (left + right) * lr, (top + bottom) * bt, near * nf, 1,
    };
    return o;
}

inline Mat4 m4LookAt(const Vec3& eye, const Vec3& target, const Vec3& up = {0, 1, 0}) {
    Vec3 z = eye - target;
    if (v3Len(z) < 1e-8f) z = {0, 0, 1};
    z = v3Normalize(z);
    Vec3 x = v3Cross(up, z);
    if (v3Len(x) < 1e-6f) x = v3Cross(Vec3{0, 0, 1}, z);
    x = v3Normalize(x);
    const Vec3 y = v3Cross(z, x);
    Mat4 o;
    o.m = {
        x.x, y.x, z.x, 0,
        x.y, y.y, z.y, 0,
        x.z, y.z, z.z, 0,
        -v3Dot(x, eye), -v3Dot(y, eye), -v3Dot(z, eye), 1,
    };
    return o;
}

inline Mat4 m4Euler(const Vec3& pos, const Vec3& rot = {0, 0, 0}, const Vec3& scale = {1, 1, 1}) {
    Mat4 m = m4Translation(pos.x, pos.y, pos.z);
    if (rot.y) m = m4Multiply(m, m4RotationY(rot.y));
    if (rot.x) m = m4Multiply(m, m4RotationX(rot.x));
    if (rot.z) m = m4Multiply(m, m4RotationZ(rot.z));
    if (scale.x != 1 || scale.y != 1 || scale.z != 1) {
        m = m4Multiply(m, m4Scaling(scale.x, scale.y, scale.z));
    }
    return m;
}

// ---------------------------------------------------------------------------
// Colour
// ---------------------------------------------------------------------------

inline float srgbToLinear(float c) {
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

inline float linearToSrgb(float c) {
    return c <= 0.0031308f ? 12.92f * c : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

inline int hexByte(char hi, char lo) {
    auto nib = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c >= 'a' && c <= 'f' ? c - 'a' + 10 : c - 'A' + 10); };
    return nib(hi) * 16 + nib(lo);
}

/** '#rrggbb' (or '#rgb') sRGB hex -> linear RGB. */
inline Vec3 colorHex(const std::string& value) {
    std::string h;
    for (char c : value) if (c != '#') h.push_back(c);
    if (h.size() == 3) {
        h = std::string{h[0], h[0], h[1], h[1], h[2], h[2]};
    } else if (h.size() > 6) {
        h.resize(6);
    }
    if (h.size() != 6) return {1, 1, 1};
    return {
        srgbToLinear(hexByte(h[0], h[1]) / 255.0f),
        srgbToLinear(hexByte(h[2], h[3]) / 255.0f),
        srgbToLinear(hexByte(h[4], h[5]) / 255.0f),
    };
}

inline Vec3 colorValue(const Vec3& v) { return v; }

// ---------------------------------------------------------------------------
// Deterministic PRNG (mulberry32) and value noise
// ---------------------------------------------------------------------------

struct Rng {
    uint32_t a;
    explicit Rng(uint32_t seed = 1) : a(seed) {}
    float operator()() {
        a += 0x6d2b79f5u;
        uint32_t t = a;
        t = (t ^ (t >> 15)) * (t | 1u);
        t ^= t + (t ^ (t >> 7)) * (t | 61u);
        return float((t ^ (t >> 14))) / 4294967296.0f;
    }
};

inline Rng makeRng(uint32_t seed = 1) { return Rng(seed); }

struct Hash {
    float table[512];
    explicit Hash(uint32_t seed = 1) {
        Rng rng(seed);
        for (float& v : table) v = rng();
    }
    float operator()(int ix, int iy = 0, int iz = 0) const {
        uint32_t h = uint32_t(ix) * 374761393u ^ uint32_t(iy) * 668265263u ^ uint32_t(iz) * 2147483647u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return table[h & 511u];
    }
};

struct Noise2D {
    Hash hash;
    explicit Noise2D(const Hash& h) : hash(h) {}
    float operator()(float x, float y) const {
        const float ix = std::floor(x), iy = std::floor(y);
        const float fx = x - ix, fy = y - iy;
        const float ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
        const int xi = int(ix), yi = int(iy);
        const float a = hash(xi, yi) * 2 - 1, b = hash(xi + 1, yi) * 2 - 1;
        const float c = hash(xi, yi + 1) * 2 - 1, d = hash(xi + 1, yi + 1) * 2 - 1;
        return lerpf(lerpf(a, b, ux), lerpf(c, d, ux), uy);
    }
};

struct Noise3D {
    Hash hash;
    explicit Noise3D(const Hash& h) : hash(h) {}
    float operator()(float x, float y, float z) const {
        const float ix = std::floor(x), iy = std::floor(y), iz = std::floor(z);
        const float fx = x - ix, fy = y - iy, fz = z - iz;
        const float ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy), uz = fz * fz * (3 - 2 * fz);
        const int xi = int(ix), yi = int(iy), zi = int(iz);
        const float n000 = hash(xi, yi, zi) * 2 - 1, n100 = hash(xi + 1, yi, zi) * 2 - 1;
        const float n010 = hash(xi, yi + 1, zi) * 2 - 1, n110 = hash(xi + 1, yi + 1, zi) * 2 - 1;
        const float n001 = hash(xi, yi, zi + 1) * 2 - 1, n101 = hash(xi + 1, yi, zi + 1) * 2 - 1;
        const float n011 = hash(xi, yi + 1, zi + 1) * 2 - 1, n111 = hash(xi + 1, yi + 1, zi + 1) * 2 - 1;
        const float a = lerpf(lerpf(n000, n100, ux), lerpf(n010, n110, ux), uy);
        const float b = lerpf(lerpf(n001, n101, ux), lerpf(n011, n111, ux), uy);
        return lerpf(a, b, uz);
    }
};

inline Noise2D makeNoise2D(uint32_t seed = 1) { return Noise2D(Hash(seed)); }
inline Noise3D makeNoise3D(uint32_t seed = 1) { return Noise3D(Hash(seed)); }

inline float fbm2(const Noise2D& noise, float x, float y, int octaves = 5, float lacunarity = 2.03f, float gain = 0.5f) {
    float amp = 0.5f, freq = 1.0f, sum = 0.0f, norm = 0.0f;
    for (int i = 0; i < octaves; i++) {
        sum += amp * noise(x * freq, y * freq);
        norm += amp;
        amp *= gain;
        freq *= lacunarity;
    }
    return norm == 0.0f ? 0.0f : sum / norm;
}

inline float fbm3(const Noise3D& noise, float x, float y, float z, int octaves = 4, float lacunarity = 2.02f, float gain = 0.5f) {
    float amp = 0.5f, freq = 1.0f, sum = 0.0f, norm = 0.0f;
    for (int i = 0; i < octaves; i++) {
        sum += amp * noise(x * freq, y * freq, z * freq);
        norm += amp;
        amp *= gain;
        freq *= lacunarity;
    }
    return norm == 0.0f ? 0.0f : sum / norm;
}

} // namespace pookoo
