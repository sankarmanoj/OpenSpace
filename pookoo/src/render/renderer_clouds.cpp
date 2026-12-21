#include "renderer_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pookoo {

using namespace render_detail;

namespace {

// ---------------------------------------------------------------------------
// Tileable 3D cloud noise, generated once at startup.
//
// R: tileable fbm (the smooth cloud body), G: low-frequency inverted Worley
// (rounded billows), B: higher-frequency inverted Worley (erosion), A: fine
// fbm (wispy detail). Sampling a single 3D texture with hardware trilinear
// filtering is far cheaper than evaluating the same field from hash noise at
// every ray-march step.
// ---------------------------------------------------------------------------

uint32_t cloudHashU(int x, int y, int z, uint32_t seed) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(z) * 2147483647u + seed;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (h ^ (h >> 16)) & 0xFFFFFFu;
}

float cloudHashF(int x, int y, int z, uint32_t seed) {
    return float(cloudHashU(x, y, z, seed)) / float(0x1000000);
}

int cloudWrap(int v, int n) {
    const int r = v % n;
    return r < 0 ? r + n : r;
}

float cloudValueNoise(float x, float y, float z, int period, uint32_t seed) {
    const int ix = int(std::floor(x));
    const int iy = int(std::floor(y));
    const int iz = int(std::floor(z));
    const float fx = x - float(ix);
    const float fy = y - float(iy);
    const float fz = z - float(iz);
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);
    const float uz = fz * fz * (3.0f - 2.0f * fz);
    const int x0 = cloudWrap(ix, period), x1 = cloudWrap(ix + 1, period);
    const int y0 = cloudWrap(iy, period), y1 = cloudWrap(iy + 1, period);
    const int z0 = cloudWrap(iz, period), z1 = cloudWrap(iz + 1, period);
    const float c000 = cloudHashF(x0, y0, z0, seed);
    const float c100 = cloudHashF(x1, y0, z0, seed);
    const float c010 = cloudHashF(x0, y1, z0, seed);
    const float c110 = cloudHashF(x1, y1, z0, seed);
    const float c001 = cloudHashF(x0, y0, z1, seed);
    const float c101 = cloudHashF(x1, y0, z1, seed);
    const float c011 = cloudHashF(x0, y1, z1, seed);
    const float c111 = cloudHashF(x1, y1, z1, seed);
    const float a = c000 + (c100 - c000) * ux;
    const float b = c010 + (c110 - c010) * ux;
    const float c = c001 + (c101 - c001) * ux;
    const float d = c011 + (c111 - c011) * ux;
    const float e = a + (b - a) * uy;
    const float f = c + (d - c) * uy;
    return e + (f - e) * uz;
}

float cloudFbm(float u, float v, float w, int cells, int octaves, uint32_t seed) {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    int period = cells;
    for (int o = 0; o < octaves; o++) {
        sum += amp * cloudValueNoise(u * float(period), v * float(period), w * float(period),
                                     period, seed + uint32_t(o) * 97u);
        norm += amp;
        amp *= 0.5f;
        period *= 2;
    }
    return sum / std::max(norm, 1e-5f);
}

float cloudWorley(float u, float v, float w, int cells, uint32_t seed) {
    const float x = u * float(cells), y = v * float(cells), z = w * float(cells);
    const int cx = int(std::floor(x)), cy = int(std::floor(y)), cz = int(std::floor(z));
    const float fx = x - float(cx), fy = y - float(cy), fz = z - float(cz);
    float best = 1e9f;
    for (int dz = -1; dz <= 1; dz++) {
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                const int nx = cloudWrap(cx + dx, cells);
                const int ny = cloudWrap(cy + dy, cells);
                const int nz = cloudWrap(cz + dz, cells);
                const uint32_t h = cloudHashU(nx, ny, nz, seed);
                const float jx = float(dx) + float(h & 1023u) * (1.0f / 1023.0f) - fx;
                const float jy = float(dy) + float((h >> 10) & 1023u) * (1.0f / 1023.0f) - fy;
                const float jz = float(dz) + float((h >> 20) & 1023u) * (1.0f / 1023.0f) - fz;
                best = std::min(best, jx * jx + jy * jy + jz * jz);
            }
        }
    }
    return 1.0f - std::min(1.0f, std::sqrt(best));
}

} // namespace

void Renderer::Impl::createCloudNoise() {
    constexpr uint32_t N = 64;
    std::vector<uint8_t> data(size_t(N) * N * N * 4);
    for (uint32_t z = 0; z < N; z++) {
        const float w = (float(z) + 0.5f) / float(N);
        for (uint32_t y = 0; y < N; y++) {
            const float v = (float(y) + 0.5f) / float(N);
            for (uint32_t x = 0; x < N; x++) {
                const float u = (float(x) + 0.5f) / float(N);
                // Warp the body coordinates with a slow periodic field so
                // puffs grow into irregular banks instead of a visible grid.
                const float wx = cloudValueNoise(u * 2.0f, v * 2.0f, w * 2.0f, 2, 0x1b873593u) - 0.5f;
                const float wy = cloudValueNoise(u * 2.0f, v * 2.0f, w * 2.0f, 2, 0xcc9e2d51u) - 0.5f;
                const float wz = cloudValueNoise(u * 2.0f, v * 2.0f, w * 2.0f, 2, 0x85ebca6bu) - 0.5f;
                const float r = cloudFbm(u + wx * 0.16f, v + wy * 0.16f, w + wz * 0.16f,
                                         4, 3, 0x51ed270bu);
                const float g = cloudWorley(u, v, w, 4, 0xa341316cu);
                const float b = cloudWorley(u, v, w, 8, 0xc8013ea4u);
                const float a = cloudFbm(u, v, w, 8, 2, 0xad90777du);
                const size_t o = (size_t(z) * N * N + size_t(y) * N + size_t(x)) * 4;
                data[o + 0] = uint8_t(clampf(r, 0.0f, 1.0f) * 255.0f + 0.5f);
                data[o + 1] = uint8_t(clampf(g, 0.0f, 1.0f) * 255.0f + 0.5f);
                data[o + 2] = uint8_t(clampf(b, 0.0f, 1.0f) * 255.0f + 0.5f);
                data[o + 3] = uint8_t(clampf(a, 0.0f, 1.0f) * 255.0f + 0.5f);
            }
        }
    }
    cloudNoise = createTexture3D(device, N, N, N, WGPUTextureFormat_RGBA8Unorm,
        WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst, "pookoo-cloud-noise");
    if (!cloudNoise) return;
    WGPUTexelCopyTextureInfo dest = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dest.texture = cloudNoise;
    dest.mipLevel = 0;
    dest.origin = WGPU_ORIGIN_3D_INIT;
    dest.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.offset = 0;
    layout.bytesPerRow = N * 4;
    layout.rowsPerImage = N;
    WGPUExtent3D extent = WGPU_EXTENT_3D_INIT;
    extent.width = N;
    extent.height = N;
    extent.depthOrArrayLayers = N;
    wgpuQueueWriteTexture(queue, &dest, data.data(), data.size(), &layout, &extent);
    cloudNoiseView = createView(cloudNoise);
}

} // namespace pookoo
