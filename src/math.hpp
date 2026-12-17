#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace aether {

constexpr float PI = 3.14159265358979323846f;
constexpr float TAU = 6.28318530717958647692f;

inline float radians(float d) { return d * (PI / 180.0f); }
inline float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float smoothstepf(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
inline float fractf(float x) { return x - std::floor(x); }

struct Vec2 {
    float x = 0.0f, y = 0.0f;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}
    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
};

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
};

inline Vec3 operator*(float s, const Vec3& v) { return v * s; }
inline float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(const Vec3& v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(const Vec3& v) {
    float l = length(v);
    return l > 1e-20f ? v / l : Vec3{0.0f, 0.0f, 1.0f};
}
inline Vec3 lerp(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }
inline Vec3 vmin(const Vec3& a, const Vec3& b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
inline Vec3 vmax(const Vec3& a, const Vec3& b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }

struct Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    Vec4() = default;
    Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    Vec4(const Vec3& v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
};

// Column-major 4x4 matrix, matching WGSL's mat4x4 layout.
struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    static Mat4 identity() { return Mat4{}; }
    static Mat4 zero() { Mat4 r; for (float& f : r.m) f = 0.0f; return r; }

    float& at(int col, int row) { return m[col * 4 + row]; }
    float at(int col, int row) const { return m[col * 4 + row]; }

    Vec3 translation() const { return {m[12], m[13], m[14]}; }
    void setTranslation(const Vec3& t) { m[12] = t.x; m[13] = t.y; m[14] = t.z; }
};

inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r = Mat4::zero();
    for (int c = 0; c < 4; ++c) {
        for (int row = 0; row < 4; ++row) {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k) s += a.m[k * 4 + row] * b.m[c * 4 + k];
            r.m[c * 4 + row] = s;
        }
    }
    return r;
}

inline Vec4 operator*(const Mat4& a, const Vec4& v) {
    return {
        a.m[0] * v.x + a.m[4] * v.y + a.m[8] * v.z + a.m[12] * v.w,
        a.m[1] * v.x + a.m[5] * v.y + a.m[9] * v.z + a.m[13] * v.w,
        a.m[2] * v.x + a.m[6] * v.y + a.m[10] * v.z + a.m[14] * v.w,
        a.m[3] * v.x + a.m[7] * v.y + a.m[11] * v.z + a.m[15] * v.w,
    };
}

inline Mat4 translate(const Vec3& t) {
    Mat4 r = Mat4::identity();
    r.m[12] = t.x; r.m[13] = t.y; r.m[14] = t.z;
    return r;
}

inline Mat4 scaleM(const Vec3& s) {
    Mat4 r = Mat4::identity();
    r.m[0] = s.x; r.m[5] = s.y; r.m[10] = s.z;
    return r;
}
inline Mat4 scaleM(float s) { return scaleM({s, s, s}); }

inline Mat4 rotateX(float a) {
    float c = std::cos(a), s = std::sin(a);
    Mat4 r = Mat4::identity();
    r.m[5] = c; r.m[6] = s; r.m[9] = -s; r.m[10] = c;
    return r;
}
inline Mat4 rotateY(float a) {
    float c = std::cos(a), s = std::sin(a);
    Mat4 r = Mat4::identity();
    r.m[0] = c; r.m[2] = -s; r.m[8] = s; r.m[10] = c;
    return r;
}
inline Mat4 rotateZ(float a) {
    float c = std::cos(a), s = std::sin(a);
    Mat4 r = Mat4::identity();
    r.m[0] = c; r.m[1] = s; r.m[4] = -s; r.m[5] = c;
    return r;
}
inline Mat4 rotateAxis(const Vec3& axisIn, float a) {
    Vec3 ax = normalize(axisIn);
    float c = std::cos(a), s = std::sin(a), t = 1.0f - c;
    Mat4 r = Mat4::identity();
    r.m[0] = c + ax.x * ax.x * t;
    r.m[1] = ax.y * ax.x * t + ax.z * s;
    r.m[2] = ax.z * ax.x * t - ax.y * s;
    r.m[4] = ax.x * ax.y * t - ax.z * s;
    r.m[5] = c + ax.y * ax.y * t;
    r.m[6] = ax.z * ax.y * t + ax.x * s;
    r.m[8] = ax.x * ax.z * t + ax.y * s;
    r.m[9] = ax.y * ax.z * t - ax.x * s;
    r.m[10] = c + ax.z * ax.z * t;
    return r;
}

inline Mat4 basisFromAxes(const Vec3& x, const Vec3& y, const Vec3& z) {
    Mat4 r = Mat4::identity();
    r.m[0] = x.x; r.m[1] = x.y; r.m[2] = x.z;
    r.m[4] = y.x; r.m[5] = y.y; r.m[6] = y.z;
    r.m[8] = z.x; r.m[9] = z.y; r.m[10] = z.z;
    return r;
}

// Builds an orthonormal frame whose local +Z points along `normal`.
inline Mat4 frameFromNormal(const Vec3& normal, const Vec3& upHint = {0.0f, 1.0f, 0.0f}) {
    Vec3 z = normalize(normal);
    Vec3 x = cross(upHint, z);
    if (length(x) < 1e-4f) {
        x = cross(Vec3{1.0f, 0.0f, 0.0f}, z);
        if (length(x) < 1e-4f) x = cross(Vec3{0.0f, 0.0f, 1.0f}, z);
    }
    x = normalize(x);
    Vec3 y = normalize(cross(z, x));
    return basisFromAxes(x, y, z);
}

// Rotation that maps the local +Y axis onto `dir`, with an extra spin around it.
inline Mat4 rotationFromUp(const Vec3& dirIn, float spin = 0.0f) {
    Vec3 dir = normalize(dirIn);
    Vec3 from{0.0f, 1.0f, 0.0f};
    float c = clampf(dot(from, dir), -1.0f, 1.0f);
    Mat4 align = Mat4::identity();
    if (c < 0.99999f) {
        Vec3 axis = cross(from, dir);
        float s = length(axis);
        if (s < 1e-6f) {
            align = rotateX(PI);
        } else {
            align = rotateAxis(axis / s, std::acos(c));
        }
    }
    return align * rotateY(spin);
}

inline Mat4 perspective(float fovY, float aspect, float nearZ, float farZ) {
    Mat4 r = Mat4::zero();
    float f = 1.0f / std::tan(fovY * 0.5f);
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = farZ / (nearZ - farZ);
    r.m[11] = -1.0f;
    r.m[14] = (nearZ * farZ) / (nearZ - farZ);
    return r;
}

inline Mat4 lookAt(const Vec3& eye, const Vec3& target, const Vec3& up) {
    Vec3 f = normalize(target - eye);
    Vec3 r = normalize(cross(f, up));
    Vec3 u = cross(r, f);
    Mat4 m = Mat4::identity();
    m.m[0] = r.x; m.m[1] = u.x; m.m[2] = -f.x; m.m[3] = 0.0f;
    m.m[4] = r.y; m.m[5] = u.y; m.m[6] = -f.y; m.m[7] = 0.0f;
    m.m[8] = r.z; m.m[9] = u.z; m.m[10] = -f.z; m.m[11] = 0.0f;
    m.m[12] = -dot(r, eye);
    m.m[13] = -dot(u, eye);
    m.m[14] = dot(f, eye);
    m.m[15] = 1.0f;
    return m;
}

struct CameraFrame {
    Vec3 pos;
    Vec3 forward;
    Vec3 right;
    Vec3 up;
    float fovY = 1.0f; // radians
    float aspect = 16.0f / 9.0f;
    Mat4 viewProj;
};

// Camera frame with roll (radians), plus optional global look yaw/pitch offsets.
inline CameraFrame makeCameraFrame(const Vec3& eye, const Vec3& target, float fovY, float aspect,
                                   float roll, float lookYaw, float lookPitch) {
    CameraFrame c;
    c.pos = eye;
    c.fovY = fovY;
    c.aspect = aspect;
    Vec3 f = normalize(target - eye);
    Vec3 r = normalize(cross(f, Vec3{0.0f, 1.0f, 0.0f}));
    Vec3 u = cross(r, f);

    // Apply user free-look offsets in the un-rolled frame.
    f = normalize(f * std::cos(lookYaw) + r * std::sin(lookYaw));
    r = normalize(cross(f, Vec3{0.0f, 1.0f, 0.0f}));
    u = cross(r, f);
    Vec3 f2 = normalize(f * std::cos(lookPitch) + u * std::sin(lookPitch));
    Vec3 u2 = normalize(u * std::cos(lookPitch) - f * std::sin(lookPitch));
    f = f2; u = u2;

    // Roll the camera around its view axis.
    float cr = std::cos(roll), sr = std::sin(roll);
    Vec3 rRolled = r * cr + u * sr;
    Vec3 uRolled = u * cr - r * sr;
    c.forward = f;
    c.right = normalize(rRolled);
    c.up = normalize(uRolled);
    c.viewProj = perspective(fovY, aspect, 0.8f, 22000.0f) * lookAt(eye, eye + c.forward, c.up);
    return c;
}

struct Probe {
    bool hit = false;
    float distance = 1e30f;
    Vec3 point;
};

inline bool raySphere(const Vec3& origin, const Vec3& dir, const Vec3& center, float radius, float& tHit) {
    Vec3 oc = origin - center;
    float b = dot(oc, dir);
    float c = dot(oc, oc) - radius * radius;
    float disc = b * b - c;
    if (disc < 0.0f) return false;
    float s = std::sqrt(disc);
    float t0 = -b - s;
    float t1 = -b + s;
    if (t0 > 0.0f) { tHit = t0; return true; }
    if (t1 > 0.0f) { tHit = t1; return true; }
    return false;
}

// ---------------------------------------------------------------------------
// Camera spline
// ---------------------------------------------------------------------------

struct CamKey {
    float t = 0.0f;
    Vec3 pos;
    Vec3 target;
    float fovDeg = 60.0f;
    float rollDeg = 0.0f;
};

struct CamSample {
    Vec3 pos;
    Vec3 target;
    float fovDeg = 60.0f;
    float rollDeg = 0.0f;
};

class CameraPath {
public:
    std::vector<CamKey> keys;
    std::vector<Vec3> posTan;
    std::vector<Vec3> tgtTan;

    void build() {
        const int n = static_cast<int>(keys.size());
        posTan.resize(n);
        tgtTan.resize(n);
        for (int i = 0; i < n; ++i) {
            if (i == 0) {
                float dt = keys[1].t - keys[0].t;
                posTan[i] = (keys[1].pos - keys[0].pos) / dt;
                tgtTan[i] = (keys[1].target - keys[0].target) / dt;
            } else if (i == n - 1) {
                float dt = keys[n - 1].t - keys[n - 2].t;
                posTan[i] = (keys[n - 1].pos - keys[n - 2].pos) / dt;
                tgtTan[i] = (keys[n - 1].target - keys[n - 2].target) / dt;
            } else {
                float dt = keys[i + 1].t - keys[i - 1].t;
                posTan[i] = (keys[i + 1].pos - keys[i - 1].pos) / dt;
                tgtTan[i] = (keys[i + 1].target - keys[i - 1].target) / dt;
            }
        }
    }

    CamSample sample(float t) const {
        CamSample s;
        const int n = static_cast<int>(keys.size());
        if (n == 0) return s;
        if (t <= keys.front().t) {
            s.pos = keys.front().pos; s.target = keys.front().target;
            s.fovDeg = keys.front().fovDeg; s.rollDeg = keys.front().rollDeg;
            return s;
        }
        if (t >= keys.back().t) {
            s.pos = keys.back().pos; s.target = keys.back().target;
            s.fovDeg = keys.back().fovDeg; s.rollDeg = keys.back().rollDeg;
            return s;
        }
        int i = 0;
        while (i + 1 < n && keys[i + 1].t <= t) ++i;
        const CamKey& a = keys[i];
        const CamKey& b = keys[i + 1];
        float dt = b.t - a.t;
        float u = clampf((t - a.t) / dt, 0.0f, 1.0f);
        float u2 = u * u, u3 = u2 * u;
        float h00 = 2 * u3 - 3 * u2 + 1;
        float h10 = u3 - 2 * u2 + u;
        float h01 = -2 * u3 + 3 * u2;
        float h11 = u3 - u2;
        s.pos = a.pos * h00 + posTan[i] * (h10 * dt) + b.pos * h01 + posTan[i + 1] * (h11 * dt);
        s.target = a.target * h00 + tgtTan[i] * (h10 * dt) + b.target * h01 + tgtTan[i + 1] * (h11 * dt);
        float us = u * u * (3.0f - 2.0f * u);
        s.fovDeg = lerpf(a.fovDeg, b.fovDeg, us);
        s.rollDeg = lerpf(a.rollDeg, b.rollDeg, us);
        return s;
    }
};

// ---------------------------------------------------------------------------
// Deterministic RNG + small CPU noise helpers used for procedural geometry
// ---------------------------------------------------------------------------

class Rng {
public:
    explicit Rng(uint32_t seed = 1u) : state_(seed * 747796405u + 2891336453u) {}
    uint32_t nextU32() {
        state_ = state_ * 747796405u + 2891336453u;
        uint32_t word = ((state_ >> ((state_ >> 28u) + 4u)) ^ state_) * 277803737u;
        return (word >> 22u) ^ word;
    }
    float next() { return static_cast<float>(nextU32() & 0x00FFFFFFu) / 16777216.0f; }
    float range(float a, float b) { return a + (b - a) * next(); }
    int rangeInt(int a, int b) { return a + static_cast<int>(nextU32() % static_cast<uint32_t>(b - a + 1)); }
    Vec3 onSphere() {
        float z = range(-1.0f, 1.0f);
        float a = range(0.0f, TAU);
        float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
        return {r * std::cos(a), z, r * std::sin(a)};
    }
private:
    uint32_t state_;
};

inline uint32_t hashU32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
inline float hashF(uint32_t x) { return static_cast<float>(hashU32(x) & 0x00FFFFFFu) / 16777216.0f; }
inline float hashF3(int x, int y, int z) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u +
                 static_cast<uint32_t>(z) * 2147483647u;
    return hashF(h);
}
inline float valueNoise3(const Vec3& p) {
    int ix = static_cast<int>(std::floor(p.x)), iy = static_cast<int>(std::floor(p.y)), iz = static_cast<int>(std::floor(p.z));
    float fx = p.x - ix, fy = p.y - iy, fz = p.z - iz;
    float ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy), uz = fz * fz * (3 - 2 * fz);
    float c000 = hashF3(ix, iy, iz), c100 = hashF3(ix + 1, iy, iz);
    float c010 = hashF3(ix, iy + 1, iz), c110 = hashF3(ix + 1, iy + 1, iz);
    float c001 = hashF3(ix, iy, iz + 1), c101 = hashF3(ix + 1, iy, iz + 1);
    float c011 = hashF3(ix, iy + 1, iz + 1), c111 = hashF3(ix + 1, iy + 1, iz + 1);
    float x00 = lerpf(c000, c100, ux), x10 = lerpf(c010, c110, ux);
    float x01 = lerpf(c001, c101, ux), x11 = lerpf(c011, c111, ux);
    return lerpf(lerpf(x00, x10, uy), lerpf(x01, x11, uy), uz);
}
inline float fbmCPU(Vec3 p, int octaves = 4) {
    float amp = 0.5f, sum = 0.0f, norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += valueNoise3(p) * amp;
        norm += amp;
        p = p * 2.02f + Vec3{17.3f, 9.1f, 3.7f};
        amp *= 0.5f;
    }
    return sum / norm;
}

} // namespace aether
