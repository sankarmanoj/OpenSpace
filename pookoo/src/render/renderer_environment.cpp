#include "renderer_internal.hpp"

#include <array>
#include <string>

namespace pookoo {

using namespace render_detail;

// ---------------------------------------------------------------------------
// Environment parameters and IBL bake
// ---------------------------------------------------------------------------

std::array<float, 40> Renderer::Impl::envParamsArray(Scene* s, int face, float eyeHeight, float diskScale) {
    std::array<float, 40> d{};
    Sky& sky = s->sky;
    const Vec3 sunDir = sky.sunDir();
    d[0] = sunDir.x; d[1] = sunDir.y; d[2] = sunDir.z; d[3] = sky.skyIntensity;
    d[4] = sky.sunColor.x * sky.directIntensity;
    d[5] = sky.sunColor.y * sky.directIntensity;
    d[6] = sky.sunColor.z * sky.directIntensity;
    d[7] = 0;
    d[8] = sky.cloudCoverage; d[9] = sky.cloudDensity; d[10] = sky.cloudAltitude; d[11] = sky.cloudSpeed;
    d[12] = sky.cloudScale; d[13] = sky.cloudDetail; d[14] = sky.cirrus; d[15] = sky.cloudBias;
    d[16] = sky.cloudSunTint.x; d[17] = sky.cloudSunTint.y; d[18] = sky.cloudSunTint.z; d[19] = sky.horizonHaze;
    d[20] = sky.cloudShade.x; d[21] = sky.cloudShade.y; d[22] = sky.cloudShade.z; d[23] = sky.starIntensity;
    d[24] = sky.mieScale; d[25] = sky.rayleighScale; d[26] = sky.mieG; d[27] = sky.skyIntensity;
    d[28] = sky.sunAngularRadius; d[29] = sky.sunDiskScale; d[30] = sky.sunDiskIntensity; d[31] = 0;
    d[32] = float(face); d[33] = eyeHeight; d[34] = s->time; d[35] = diskScale;
    return d;
}

void Renderer::Impl::beginEnvPass(WGPUCommandEncoder encoder, WGPUTextureView view) {
    WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    ca.view = view;
    ca.clearValue.r = 0; ca.clearValue.g = 0; ca.clearValue.b = 0; ca.clearValue.a = 1;
    ca.loadOp = WGPULoadOp_Clear;
    ca.storeOp = WGPUStoreOp_Store;
    WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rd.label = sv("pookoo-env-pass");
    rd.colorAttachmentCount = 1;
    rd.colorAttachments = &ca;
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &rd);
    // Caller sets pipeline / bind group and draws; we return through a tiny
    // closure-free path by drawing a full-screen triangle here would be
    // wrong for varying pipelines, so this helper is unused.
    (void)pass;
}

void Renderer::Impl::bakeEnvironment(Scene* s) {
    Sky& sky = s->sky;
    const std::string key = sky.key();
    if (env.valid && env.key == key) return;
    WGPUCommandEncoderDescriptor ed = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
    ed.label = sv("pookoo-env-bake");
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device, &ed);
    if (!encoder) return;
    auto renderSource = [&](uint32_t size, float diskScale, const char* label) -> WGPUTexture {
        WGPUTexture tex = makeCubeTexture(size, 1, label);
        for (int face = 0; face < 6; face++) {
            const auto data = envParamsArray(s, face, 18.0f, diskScale);
            WGPUBuffer ubo = makeSmallUniform(data.data(), uint32_t(data.size() * sizeof(float)), "pookoo-env-source-ubo");
            WGPUBindGroupEntry be = bufferEntry(0, ubo);
            WGPUBindGroup bg = createBindGroup(device, envSourceLayout, "pookoo-env-source-bind", &be, 1);
            WGPUTextureView view = createFaceView(tex, uint32_t(face));
            WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            ca.view = view;
            ca.clearValue.r = 0; ca.clearValue.g = 0; ca.clearValue.b = 0; ca.clearValue.a = 1;
            ca.loadOp = WGPULoadOp_Clear;
            ca.storeOp = WGPUStoreOp_Store;
            WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            rd.label = sv("pookoo-env-source");
            rd.colorAttachmentCount = 1;
            rd.colorAttachments = &ca;
            WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &rd);
            wgpuRenderPassEncoderSetPipeline(pass, pipelines.envSource);
            wgpuRenderPassEncoderSetBindGroup(pass, 0, bg, 0, nullptr);
            wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
            wgpuRenderPassEncoderEnd(pass);
            wgpuRenderPassEncoderRelease(pass);
        }
        return tex;
    };
    WGPUTexture specSource = renderSource(ENV_SOURCE_SPEC_SIZE, 0.0f, "pookoo-env-spec-source");
    WGPUTexture diffSource = renderSource(ENV_SOURCE_DIFF_SIZE, 0.0f, "pookoo-env-diff-source");
    WGPUTextureView specCube = createCubeView(specSource, 1);
    WGPUTextureView diffCube = createCubeView(diffSource, 1);

    WGPUTexture envCube = makeCubeTexture(ENV_CUBE_SIZE, ENV_CUBE_MIPS, "pookoo-env-cube");
    auto filterBind = [&](WGPUTextureView view, int face, float roughness) -> WGPUBindGroup {
        const float data[4] = {float(face), roughness, 0.0f, 0.0f};
        WGPUBuffer ubo = makeSmallUniform(data, sizeof(data), "pookoo-env-filter-ubo");
        WGPUBindGroupEntry be[3] = {
            textureBinding(0, view),
            samplerBinding(1, linearSampler),
            bufferEntry(2, ubo),
        };
        return createBindGroup(device, envFilterLayout, "pookoo-env-filter-bind", be, 3);
    };
    auto runFilterPass = [&](WGPUTexture target, int face, uint32_t mip, float roughness,
                             WGPURenderPipeline pipeline, WGPUTextureView sourceView) {
        WGPUBindGroup bg = filterBind(sourceView, face, roughness);
        WGPUTextureView view = createFaceView(target, uint32_t(face), mip);
        WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca.view = view;
        ca.clearValue.r = 0; ca.clearValue.g = 0; ca.clearValue.b = 0; ca.clearValue.a = 1;
        ca.loadOp = WGPULoadOp_Clear;
        ca.storeOp = WGPUStoreOp_Store;
        WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rd.colorAttachmentCount = 1;
        rd.colorAttachments = &ca;
        WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &rd);
        wgpuRenderPassEncoderSetPipeline(pass, pipeline);
        wgpuRenderPassEncoderSetBindGroup(pass, 0, bg, 0, nullptr);
        wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
        wgpuRenderPassEncoderEnd(pass);
        wgpuRenderPassEncoderRelease(pass);
    };
    for (int mip = 0; mip < ENV_CUBE_MIPS; mip++) {
        const float roughness = ENV_CUBE_MIPS > 1 ? float(mip) / float(ENV_CUBE_MIPS - 1) : 0.0f;
        for (int face = 0; face < 6; face++) {
            runFilterPass(envCube, face, uint32_t(mip), roughness, pipelines.envPrefilter, specCube);
        }
    }
    WGPUTexture irradiance = makeCubeTexture(IRRADIANCE_SIZE, 1, "pookoo-env-irradiance");
    for (int face = 0; face < 6; face++) {
        runFilterPass(irradiance, face, 0, 0.0f, pipelines.envIrradiance, diffCube);
    }

    WGPUCommandBufferDescriptor cbd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
    WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(encoder, &cbd);
    wgpuQueueSubmit(queue, 1, &cmd);
    wgpuCommandBufferRelease(cmd);
    wgpuCommandEncoderRelease(encoder);

    WGPUTextureView envCubeView = createCubeView(envCube, ENV_CUBE_MIPS);
    WGPUTextureView irradianceView = createCubeView(irradiance, 1);

    Env old = env;
    env = Env{};
    env.valid = true;
    env.key = key;
    env.specSource = specSource;
    env.diffSource = diffSource;
    env.envCube = envCube;
    env.irradiance = irradiance;
    env.envCubeView = envCubeView;
    env.irradianceView = irradianceView;
    env.maxMip = ENV_CUBE_MIPS - 1;

    if (old.valid) {
        if (old.envCubeView) wgpuTextureViewRelease(old.envCubeView);
        if (old.irradianceView) wgpuTextureViewRelease(old.irradianceView);
        if (old.envCube) wgpuTextureDestroy(old.envCube);
        if (old.irradiance) wgpuTextureDestroy(old.irradiance);
        if (old.specSource) wgpuTextureDestroy(old.specSource);
        if (old.diffSource) wgpuTextureDestroy(old.diffSource);
    }
    stats.envBakes++;
    rebuildFrameBindGroup();
}

// ---------------------------------------------------------------------------
// Frame bind groups (rebuilt when the environment or shadow map changes)
// ---------------------------------------------------------------------------

void Renderer::Impl::rebuildFrameBindGroup() {
    if (!device || !env.valid || !shadowTextureView) return;
    if (!targets.viewZResolvedView) return;
    WGPUBindGroupEntry entries[10] = {
        bufferEntry(0, frameUBO, FRAME_BYTES),
        textureBinding(1, env.envCubeView),
        samplerBinding(2, linearSampler),
        textureBinding(3, env.irradianceView),
        textureBinding(4, shadowTextureView),
        samplerBinding(5, shadowSampler),
        textureBinding(6, nullptr),
        textureBinding(7, particleNoiseView),
        samplerBinding(8, repeatSampler),
        textureBinding(9, terrainMapView),
    };
    entries[6].textureView = dummyDepthView;
    WGPUBindGroup opaque = createBindGroup(device, frameLayout, "pookoo-frame-bind-opaque", entries, 10);
    entries[6].textureView = targets.viewZResolvedView;
    WGPUBindGroup effects = createBindGroup(device, frameLayout, "pookoo-frame-bind-effects", entries, 10);
    if (frameBindGroup) wgpuBindGroupRelease(frameBindGroup);
    if (frameBindGroupOpaque) wgpuBindGroupRelease(frameBindGroupOpaque);
    frameBindGroupOpaque = opaque;
    frameBindGroup = effects;
}

} // namespace pookoo
