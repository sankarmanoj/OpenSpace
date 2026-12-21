#include "renderer_internal.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace pookoo {

using namespace render_detail;

// ---------------------------------------------------------------------------
// Frame-wide uniform buffers, dummy depth and shadow map
// ---------------------------------------------------------------------------

void Renderer::Impl::createFrameResources() {
    frameUBO = createBuffer(device, FRAME_BYTES, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, "pookoo-frame");
    shadowDataUBO = createBuffer(device, 64, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, "pookoo-shadow-frame");
    postUBO = createBuffer(device, 64, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, "pookoo-post");
    WGPUBindGroupEntry e = bufferEntry(0, shadowDataUBO);
    shadowBindGroup = createBindGroup(device, shadowLayout, "pookoo-shadow-bind", &e, 1);
    dummyDepth = createTexture(device, 1, 1, 1, WGPUTextureFormat_R16Float,
                               WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst, 1, 1, "pookoo-dummy-depth");
    dummyDepthView = createView(dummyDepth);
    createShadowMap(shadowSize);
}

void Renderer::Impl::createShadowMap(uint32_t size) {
    if (shadowTexture) wgpuTextureDestroy(shadowTexture);
    if (shadowTextureView) wgpuTextureViewRelease(shadowTextureView);
    shadowSize = size;
    shadowTexture = createTexture(device, size, size, 1, WGPUTextureFormat_Depth32Float,
                                  WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding,
                                  1, 1, "pookoo-shadow-map");
    shadowTextureView = createView(shadowTexture);
    if (frameBindGroup && env.valid) rebuildFrameBindGroup();
}

// ---------------------------------------------------------------------------
// MSAA/HDR/depth/viewZ/bloom render targets
// ---------------------------------------------------------------------------

void Renderer::Impl::destroyTargets() {
    Targets& t = targets;
    if (t.msaaColor) wgpuTextureDestroy(t.msaaColor);
    if (t.depth) wgpuTextureDestroy(t.depth);
    if (t.msaaViewZ) wgpuTextureDestroy(t.msaaViewZ);
    if (t.viewZResolved) wgpuTextureDestroy(t.viewZResolved);
    if (t.hdrResolved) wgpuTextureDestroy(t.hdrResolved);
    if (t.msaaColorView) wgpuTextureViewRelease(t.msaaColorView);
    if (t.depthView) wgpuTextureViewRelease(t.depthView);
    if (t.msaaViewZView) wgpuTextureViewRelease(t.msaaViewZView);
    if (t.viewZResolvedView) wgpuTextureViewRelease(t.viewZResolvedView);
    if (t.hdrResolvedView) wgpuTextureViewRelease(t.hdrResolvedView);
    for (int i = 0; i < BLOOM_LEVELS; i++) {
        if (t.bloom[size_t(i)]) wgpuTextureDestroy(t.bloom[size_t(i)]);
        if (t.bloomViews[size_t(i)]) wgpuTextureViewRelease(t.bloomViews[size_t(i)]);
        if (t.bloomBindGroups[size_t(i)]) wgpuBindGroupRelease(t.bloomBindGroups[size_t(i)]);
        if (t.bloomUbos[size_t(i)]) wgpuBufferDestroy(t.bloomUbos[size_t(i)]);
    }
    if (t.cloudBindGroup) wgpuBindGroupRelease(t.cloudBindGroup);
    if (t.compositeBindGroup) wgpuBindGroupRelease(t.compositeBindGroup);
    t = Targets{};
}

void Renderer::Impl::createTargets() {
    if (!ready) return;
    destroyTargets();
    Targets& t = targets;
    const uint32_t w = uint32_t(std::max(2, renderWidth));
    const uint32_t h = uint32_t(std::max(2, renderHeight));
    t.msaaColor = createTexture(device, w, h, 1, WGPUTextureFormat_RGBA16Float,
        WGPUTextureUsage_RenderAttachment, 1, SAMPLES, "pookoo-msaa-color");
    t.depth = createTexture(device, w, h, 1, WGPUTextureFormat_Depth32Float,
        WGPUTextureUsage_RenderAttachment, 1, SAMPLES, "pookoo-msaa-depth");
    t.msaaViewZ = createTexture(device, w, h, 1, WGPUTextureFormat_R16Float,
        WGPUTextureUsage_RenderAttachment, 1, SAMPLES, "pookoo-msaa-viewz");
    t.viewZResolved = createTexture(device, w, h, 1, WGPUTextureFormat_R16Float,
        WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding, 1, 1, "pookoo-viewz-resolved");
    t.hdrResolved = createTexture(device, w, h, 1, WGPUTextureFormat_RGBA16Float,
        WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding, 1, 1, "pookoo-hdr-resolved");
    t.msaaColorView = createView(t.msaaColor);
    t.depthView = createView(t.depth);
    t.msaaViewZView = createView(t.msaaViewZ);
    t.viewZResolvedView = createView(t.viewZResolved);
    t.hdrResolvedView = createView(t.hdrResolved);

    uint32_t bw = std::max(1u, w >> 1);
    uint32_t bh = std::max(1u, h >> 1);
    std::array<std::array<uint32_t, 2>, BLOOM_LEVELS> bloomSizes{};
    for (int i = 0; i < BLOOM_LEVELS; i++) {
        t.bloom[size_t(i)] = createTexture(device, bw, bh, 1, WGPUTextureFormat_RGBA16Float,
            WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding, 1, 1, "pookoo-bloom");
        t.bloomViews[size_t(i)] = createView(t.bloom[size_t(i)]);
        bloomSizes[size_t(i)] = {bw, bh};
        bw = std::max(1u, bw >> 1);
        bh = std::max(1u, bh >> 1);
    }
    auto makeBloomBind = [&](WGPUTextureView source, float tx, float ty, float threshold, float knee) {
        const float data[8] = {tx, ty, threshold, knee, 0, 0, 0, 0};
        WGPUBuffer ubo = makeSmallUniform(data, sizeof(data), "pookoo-bloom-params");
        WGPUBindGroupEntry be[3] = {
            textureBinding(0, source),
            samplerBinding(1, linearSampler),
            bufferEntry(2, ubo),
        };
        WGPUBindGroup bg = createBindGroup(device, bloomLayout, "pookoo-bloom-bind", be, 3);
        return std::pair<WGPUBindGroup, WGPUBuffer>(bg, ubo);
    };
    {
        auto [bg, ubo] = makeBloomBind(t.hdrResolvedView, 1.0f / float(w), 1.0f / float(h), 1.0f, 0.5f);
        t.bloomBindGroups[0] = bg;
        t.bloomUbos[0] = ubo;
    }
    for (int i = 1; i < BLOOM_LEVELS; i++) {
        const auto& sz = bloomSizes[size_t(i - 1)];
        auto [bg, ubo] = makeBloomBind(t.bloomViews[size_t(i - 1)], 1.0f / float(sz[0]), 1.0f / float(sz[1]), 0.0f, 0.0f);
        t.bloomBindGroups[size_t(i)] = bg;
        t.bloomUbos[size_t(i)] = ubo;
    }
    std::vector<WGPUBindGroupEntry> entries;
    entries.push_back(textureBinding(0, t.hdrResolvedView));
    entries.push_back(samplerBinding(1, linearSampler));
    entries.push_back(textureBinding(2, t.viewZResolvedView));
    for (int i = 0; i < BLOOM_LEVELS; i++) entries.push_back(textureBinding(uint32_t(3 + i), t.bloomViews[size_t(i)]));
    entries.push_back(bufferEntry(uint32_t(3 + BLOOM_LEVELS), postUBO));
    t.compositeBindGroup = createBindGroup(device, compositeLayout, "pookoo-composite-bind", entries.data(), entries.size());
    if (cloudNoiseView) {
        WGPUBindGroupEntry cloudEntries[6] = {
            textureBinding(0, t.hdrResolvedView),
            textureBinding(1, t.viewZResolvedView),
            samplerBinding(2, linearSampler),
            bufferEntry(3, frameUBO, FRAME_BYTES),
            textureBinding(4, cloudNoiseView),
            samplerBinding(5, repeatSampler),
        };
        t.cloudBindGroup = createBindGroup(device, cloudLayout, "pookoo-cloud-bind", cloudEntries, 6);
    }
    if (env.valid) rebuildFrameBindGroup();
}

} // namespace pookoo
