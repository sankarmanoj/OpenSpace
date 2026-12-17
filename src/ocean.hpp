#pragma once

#include "math.hpp"

namespace aether {

// ---------------------------------------------------------------------------
// Nyx-9 ocean wave field — shared by CPU-side boat physics and the WGSL water.
// The same table is mirrored by WAVE_AK / WAVE_BK in shaders/scene.wgsl.
// Units are world units (~metres); wave trains are deep-water Gerstner waves.
// ---------------------------------------------------------------------------

struct OceanWaveDef {
    float dx, dz;   // propagation direction (normalised)
    float k;        // wavenumber = 2*pi / wavelength
    float amp;      // vertical amplitude
    float omega;    // angular frequency
    float phase;
    float steep;    // Gerstner steepness contribution
};

inline const OceanWaveDef kOceanWaves[6] = {
    { 0.280000f, 0.960000f, 0.040277f, 2.600f, 0.72287f, 0.000f, 0.820f}, // 156 u swell
    {-0.502620f, 0.864507f, 0.058178f, 1.900f, 0.86878f, 1.300f, 0.740f}, // 108 u
    { 0.721988f, 0.691905f, 0.084908f, 1.250f, 1.04956f, 2.400f, 0.660f}, // 74 u
    {-0.860129f, 0.510077f, 0.125664f, 0.780f, 1.27684f, 4.100f, 0.580f}, // 50 u
    { 0.940376f, 0.340136f, 0.202683f, 0.440f, 1.62159f, 5.300f, 0.480f}, // 31 u
    {-0.160018f, 0.987114f, 0.322215f, 0.220f, 2.04458f, 2.000f, 0.360f}, // 19.5 u chop
};

constexpr float kOceanSteepSum = 3.64f;

struct OceanSample {
    float h = 0.0f;
    float gx = 0.0f;
    float gz = 0.0f;
    float fold = 0.0f; // normalised crest compression, 0..1
    float dx = 0.0f;   // Gerstner horizontal displacement
    float dz = 0.0f;
};

inline OceanSample oceanSampleCpu(float x, float z, float t) {
    OceanSample s;
    for (int i = 0; i < 6; ++i) {
        const OceanWaveDef& w = kOceanWaves[i];
        float th = w.k * (w.dx * x + w.dz * z) - w.omega * t + w.phase;
        float sn = std::sin(th);
        float cs = std::cos(th);
        s.h += w.amp * sn;
        s.gx += w.amp * w.dx * w.k * cs;
        s.gz += w.amp * w.dz * w.k * cs;
        s.fold += w.steep * cs;
        float q = w.steep / (w.k * 6.0f);
        s.dx += w.dx * q * cs;
        s.dz += w.dz * q * cs;
    }
    s.fold /= kOceanSteepSum;
    return s;
}

inline float oceanHeightCpu(float x, float z, float t) {
    return oceanSampleCpu(x, z, t).h;
}

// Height of the displaced Gerstner surface at a world xz, found by inverting
// p_world = p_base + displacement(p_base). Used to sit boats and foam on the
// same surface the GPU draws.
inline float oceanSurfaceHeightCpu(float x, float z, float t) {
    float bx = x, bz = z;
    for (int i = 0; i < 4; ++i) {
        OceanSample s = oceanSampleCpu(bx, bz, t);
        bx = x - s.dx;
        bz = z - s.dz;
    }
    return oceanSampleCpu(bx, bz, t).h;
}

} // namespace aether
