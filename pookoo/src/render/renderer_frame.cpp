#include "renderer_internal.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace pookoo {

using namespace render_detail;

// ---------------------------------------------------------------------------
// Shadow fit and per-frame uniforms
// ---------------------------------------------------------------------------

Renderer::Impl::ShadowFit Renderer::Impl::fitShadow(Scene* s) {
    const Vec3 d = s->sky.sunDir();
    const Bounds bounds = s->computeCasterBounds();
    const float padXZ = s->shadowPadXZ, padY = s->shadowPadY;
    // Keep the fit centred on the casters themselves. Ground scenes include
    // the terrain in their bounds, while off-world scenes (the orbit pod)
    // live hundreds of kilometres above the local zero plane.
    const Vec3 bmin{bounds.min.x - padXZ, bounds.min.y - padY, bounds.min.z - padXZ};
    const Vec3 bmax{bounds.max.x + padXZ, bounds.max.y + padY, bounds.max.z + padXZ};
    const Vec3 center{(bmin.x + bmax.x) * 0.5f, (bmin.y + bmax.y) * 0.5f, (bmin.z + bmax.z) * 0.5f};
    const float dist = 600.0f;
    // d points toward the sun: put the shadow camera on the sunward side,
    // looking back at the casters so depth increases away from the sun.
    const Vec3 eye{center.x + d.x * dist, center.y + d.y * dist, center.z + d.z * dist};
    const Mat4 lightView = m4LookAt(eye, center, {0, 1, 0});
    float minX = 1e30f, maxX = -1e30f, minY = 1e30f, maxY = -1e30f, minZ = 1e30f, maxZ = -1e30f;
    for (int i = 0; i < 8; i++) {
        const Vec3 c{
            (i & 1) ? bmax.x : bmin.x,
            (i & 2) ? bmax.y : bmin.y,
            (i & 4) ? bmax.z : bmin.z,
        };
        const Vec3 p = m4TransformPoint(lightView, c);
        minX = std::min(minX, p.x); maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
        minZ = std::min(minZ, p.z); maxZ = std::max(maxZ, p.z);
    }
    const float margin = 3.0f;
    const float near = std::max(0.5f, -maxZ - margin);
    const float far = -minZ + margin;
    const Mat4 lightProj = m4Ortho(minX - margin, maxX + margin, minY - margin, maxY + margin, near, far);
    ShadowFit fit;
    fit.viewProj = m4Multiply(lightProj, lightView);
    fit.lightView = lightView;
    fit.near = near;
    fit.far = far;
    return fit;
}

void Renderer::Impl::writeCameraFrame(Scene* s, PerspectiveCamera& cam, const ShadowFit& shadow) {
    Sky& sky = s->sky;
    float* d = frameUboData.data();
    for (int i = 0; i < 16; i++) d[i] = cam.viewProj[i];
    for (int i = 0; i < 16; i++) d[16 + i] = cam.invViewProj[i];
    for (int i = 0; i < 16; i++) d[32 + i] = cam.view[i];
    for (int i = 0; i < 16; i++) d[48 + i] = cam.proj[i];
    for (int i = 0; i < 16; i++) d[64 + i] = shadow.viewProj[i];
    d[80] = cam.position.x; d[81] = cam.position.y; d[82] = cam.position.z; d[83] = s->time;
    const Vec3 sunDir = sky.sunDir();
    d[84] = sunDir.x; d[85] = sunDir.y; d[86] = sunDir.z; d[87] = sky.skyIntensity;
    d[88] = sky.sunColor.x * sky.directIntensity;
    d[89] = sky.sunColor.y * sky.directIntensity;
    d[90] = sky.sunColor.z * sky.directIntensity;
    d[91] = 1.0f;
    d[92] = s->fog.density; d[93] = s->fog.heightFalloff; d[94] = s->fog.baseHeight; d[95] = s->fog.maxOpacity;
    d[96] = s->fog.color.x; d[97] = s->fog.color.y; d[98] = s->fog.color.z; d[99] = s->fog.sunScatter;
    d[100] = float(renderWidth); d[101] = float(renderHeight);
    d[102] = 1.0f / float(renderWidth); d[103] = 1.0f / float(renderHeight);
    d[104] = sky.cloudCoverage; d[105] = sky.cloudDensity; d[106] = sky.cloudAltitude; d[107] = sky.cloudSpeed;
    d[108] = sky.cloudScale; d[109] = sky.cloudDetail; d[110] = sky.cirrus; d[111] = sky.cloudBias;
    d[112] = sky.cloudSunTint.x; d[113] = sky.cloudSunTint.y; d[114] = sky.cloudSunTint.z; d[115] = sky.horizonHaze;
    d[116] = sky.cloudShade.x; d[117] = sky.cloudShade.y; d[118] = sky.cloudShade.z; d[119] = sky.starIntensity;
    d[120] = sky.mieScale; d[121] = sky.rayleighScale; d[122] = sky.mieG; d[123] = sky.skyIntensity;
    d[124] = sky.sunAngularRadius; d[125] = sky.sunDiskScale; d[126] = sky.sunDiskIntensity; d[127] = 0;
    for (int i = 0; i < 4; i++) {
        if (size_t(i) < s->pointLights.size()) {
            const PointLight& li = s->pointLights[size_t(i)];
            d[128 + i * 4] = li.position.x; d[129 + i * 4] = li.position.y; d[130 + i * 4] = li.position.z; d[131 + i * 4] = li.radius;
            d[144 + i * 4] = li.color.x * li.intensity; d[145 + i * 4] = li.color.y * li.intensity;
            d[146 + i * 4] = li.color.z * li.intensity; d[147 + i * 4] = 0;
        } else {
            for (int k = 0; k < 4; k++) { d[128 + i * 4 + k] = 0; d[144 + i * 4 + k] = 0; }
        }
    }
    d[160] = 1.0f / float(shadowSize);
    d[161] = 0.00035f;
    d[162] = 0.055f;
    d[163] = 1.0f;
    d[164] = env.valid ? float(env.maxMip) : 0.0f;
    d[165] = float(ENV_SOURCE_SPEC_SIZE);
    d[166] = float(IRRADIANCE_SIZE);
    d[167] = 0;
    d[168] = sky.cloudOffset.x; d[169] = sky.cloudOffset.y; d[170] = sky.cloudThickness; d[171] = 0;
    d[172] = s->misc.x; d[173] = s->misc.y; d[174] = s->misc.z; d[175] = s->misc.w;
    d[176] = s->terrainMapTransform.x; d[177] = s->terrainMapTransform.y;
    d[178] = s->terrainMapTransform.z; d[179] = s->terrainMapTransform.w;
    d[180] = s->terrainMapRange.x; d[181] = s->terrainMapRange.y;
    d[182] = s->terrainMapRange.z; d[183] = s->terrainMapRange.w;
    wgpuQueueWriteBuffer(queue, frameUBO, 0, d, FRAME_BYTES);
}

void Renderer::Impl::writeShadowFrame(const ShadowFit& shadow) {
    for (int i = 0; i < 16; i++) shadowData[size_t(i)] = shadow.viewProj[i];
    wgpuQueueWriteBuffer(queue, shadowDataUBO, 0, shadowData.data(), 64);
}

void Renderer::Impl::writePostFrame(Scene* s, PerspectiveCamera& cam) {
    const PostSettings& post = s->post;
    float* d = postData.data();
    d[0] = post.exposure; d[1] = post.bloomIntensity; d[2] = post.saturation; d[3] = post.contrast;
    d[4] = post.vignette; d[5] = post.grain; d[6] = post.chromaticAberration; d[7] = 0.0f;
    const Vec3 sunDir = s->sky.sunDir();
    const Vec3 farPoint{
        cam.position.x + sunDir.x * 50000.0f,
        cam.position.y + sunDir.y * 50000.0f,
        cam.position.z + sunDir.z * 50000.0f,
    };
    const Mat4& m = cam.viewProj;
    const float w = m[3] * farPoint.x + m[7] * farPoint.y + m[11] * farPoint.z + m[15];
    float su = -10.0f, sv = -10.0f;
    if (w > 0.0f) {
        const float nx = (m[0] * farPoint.x + m[4] * farPoint.y + m[8] * farPoint.z + m[12]) / w;
        const float ny = (m[1] * farPoint.x + m[5] * farPoint.y + m[9] * farPoint.z + m[13]) / w;
        su = nx * 0.5f + 0.5f;
        sv = 0.5f - ny * 0.5f;
    }
    d[8] = su; d[9] = sv; d[10] = float(outputWidth) / float(outputHeight); d[11] = s->time;
    d[12] = float(outputWidth); d[13] = float(outputHeight); d[14] = 0; d[15] = 0;
    sunScreenU = su;
    sunScreenV = sv;
    const float halfFov = cam.fovY * DEG * 0.5f;
    sunScreenRadius = 0.5f * std::tan(s->sky.sunAngularRadius) /
                      std::max(std::tan(halfFov), 1e-4f);
    wgpuQueueWriteBuffer(queue, postUBO, 0, d, 64);
}

void Renderer::Impl::updateBloomPrefilter(Scene* s) {
    if (!targets.bloomUbos[0]) return;
    bloomPrefilterData[0] = 1.0f / float(renderWidth);
    bloomPrefilterData[1] = 1.0f / float(renderHeight);
    bloomPrefilterData[2] = s->post.bloomThreshold;
    bloomPrefilterData[3] = s->post.bloomKnee;
    bloomPrefilterData[4] = sunScreenU;
    bloomPrefilterData[5] = sunScreenV;
    bloomPrefilterData[6] = float(renderWidth) / float(renderHeight);
    bloomPrefilterData[7] = sunScreenRadius;
    wgpuQueueWriteBuffer(queue, targets.bloomUbos[0], 0, bloomPrefilterData.data(), 32);
}

// ---------------------------------------------------------------------------
// Frame graph submission
// ---------------------------------------------------------------------------

void Renderer::Impl::render(Scene* s) {
    if (!ready || !s || !targets.compositeBindGroup || !env.valid || !frameBindGroup) return;
    PerspectiveCamera& cam = s->camera;
    cam.update(float(renderWidth) / float(renderHeight));
    s->updateWorld();
    updateDynamicMeshes(s);
    updateDynamicFx();
    const ShadowFit shadow = fitShadow(s);
    writeCameraFrame(s, cam, shadow);
    writeShadowFrame(shadow);
    writePostFrame(s, cam);
    updateBloomPrefilter(s);

    const std::vector<Mesh*> meshes = s->meshes();
    std::vector<DrawItem> opaque, transparent;
    float triangles = 0.0f;
    int casters = 0;
    for (Mesh* mesh : meshes) {
        MeshGpu& g = ensureMesh(mesh);
        triangles += g.triangles;
        if (mesh->castShadow) casters++;
        (g.transparent ? transparent : opaque).push_back({mesh, &g});
    }
    std::sort(opaque.begin(), opaque.end(), [](const DrawItem& a, const DrawItem& b) {
        return a.gpu->pipelineKey < b.gpu->pipelineKey;
    });
    const Vec3 camPos = cam.position;
    std::sort(transparent.begin(), transparent.end(), [&](const DrawItem& a, const DrawItem& b) {
        const Vec3 ca{a.gpu->boundsCenter[0], a.gpu->boundsCenter[1], a.gpu->boundsCenter[2]};
        const Vec3 cb{b.gpu->boundsCenter[0], b.gpu->boundsCenter[1], b.gpu->boundsCenter[2]};
        return v3Dist(cb, camPos) < v3Dist(ca, camPos);
    });
    stats.draws = int(meshes.size());
    stats.triangles = triangles;
    stats.casters = casters;

    WGPUCommandEncoderDescriptor ed = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
    ed.label = sv("pookoo-frame-opaque");
    WGPUCommandEncoder encoderOpaque = wgpuDeviceCreateCommandEncoder(device, &ed);
    if (!encoderOpaque) return;

    // 1. Shadow map.
    {
        WGPURenderPassDepthStencilAttachment da = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
        da.view = shadowTextureView;
        da.depthClearValue = 1.0f;
        da.depthLoadOp = WGPULoadOp_Clear;
        da.depthStoreOp = WGPUStoreOp_Store;
        WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rd.label = sv("pookoo-shadow-pass");
        rd.depthStencilAttachment = &da;
        WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoderOpaque, &rd);
        wgpuRenderPassEncoderSetPipeline(pass, pipelines.shadow);
        wgpuRenderPassEncoderSetBindGroup(pass, 0, shadowBindGroup, 0, nullptr);
        for (const DrawItem& item : opaque) {
            if (!item.mesh->castShadow) continue;
            MeshGpu& g = *item.gpu;
            wgpuRenderPassEncoderSetBindGroup(pass, 1, g.objectBindGroup, 0, nullptr);
            wgpuRenderPassEncoderSetVertexBuffer(pass, 0, g.positions, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetIndexBuffer(pass, g.indexBuffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderDrawIndexed(pass, g.indexCount, 1, 0, 0, 0);
        }
        wgpuRenderPassEncoderEnd(pass);
        wgpuRenderPassEncoderRelease(pass);
    }

    // 2. Scene pass A: sky + opaque geometry.
    {
        WGPURenderPassColorAttachment ca[2];
        ca[0] = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca[0].view = targets.msaaColorView;
        ca[0].clearValue.r = 0; ca[0].clearValue.g = 0; ca[0].clearValue.b = 0; ca[0].clearValue.a = 1;
        ca[0].loadOp = WGPULoadOp_Clear;
        ca[0].storeOp = WGPUStoreOp_Store;
        ca[1] = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca[1].view = targets.msaaViewZView;
        ca[1].resolveTarget = targets.viewZResolvedView;
        ca[1].clearValue.r = 60000; ca[1].clearValue.g = 0; ca[1].clearValue.b = 0; ca[1].clearValue.a = 0;
        ca[1].loadOp = WGPULoadOp_Clear;
        ca[1].storeOp = WGPUStoreOp_Store;
        WGPURenderPassDepthStencilAttachment da = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
        da.view = targets.depthView;
        da.depthClearValue = 1.0f;
        da.depthLoadOp = WGPULoadOp_Clear;
        da.depthStoreOp = WGPUStoreOp_Store;
        WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rd.label = sv("pookoo-scene-opaque");
        rd.colorAttachmentCount = 2;
        rd.colorAttachments = ca;
        rd.depthStencilAttachment = &da;
        WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoderOpaque, &rd);
        wgpuRenderPassEncoderSetPipeline(pass, pipelines.sky);
        wgpuRenderPassEncoderSetBindGroup(pass, 0, frameBindGroupOpaque, 0, nullptr);
        wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
        WGPURenderPipeline current = nullptr;
        for (const DrawItem& item : opaque) {
            MeshGpu& g = *item.gpu;
            if (g.pipeline != current) {
                current = g.pipeline;
                wgpuRenderPassEncoderSetPipeline(pass, current);
                wgpuRenderPassEncoderSetBindGroup(pass, 0, frameBindGroupOpaque, 0, nullptr);
            }
            wgpuRenderPassEncoderSetBindGroup(pass, 1, g.objectBindGroup, 0, nullptr);
            wgpuRenderPassEncoderSetVertexBuffer(pass, 0, g.positions, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetVertexBuffer(pass, 1, g.normals, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetVertexBuffer(pass, 2, g.uvs, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetVertexBuffer(pass, 3, g.tangents, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetIndexBuffer(pass, g.indexBuffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderDrawIndexed(pass, g.indexCount, 1, 0, 0, 0);
        }
        wgpuRenderPassEncoderEnd(pass);
        wgpuRenderPassEncoderRelease(pass);
    }
    {
        WGPUCommandBufferDescriptor cbd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(encoderOpaque, &cbd);
        wgpuQueueSubmit(queue, 1, &cmd);
        wgpuCommandBufferRelease(cmd);
        wgpuCommandEncoderRelease(encoderOpaque);
    }

    WGPUCommandEncoderDescriptor ed2 = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
    ed2.label = sv("pookoo-frame-effects");
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device, &ed2);
    if (!encoder) return;

    // 3. Volumetric cloud layer. Resolve the opaque scene colour, then
    //    composite a world-space ray-marched cloud deck over it, writing
    //    the result back into the MSAA target that the transparent pass
    //    will load. This keeps clouds behind particles and decals.
    if (s->sky.cloudCoverage > 0.001f && s->sky.cloudThickness > 0.0f && targets.cloudBindGroup) {
        {
            WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            ca.view = targets.msaaColorView;
            ca.resolveTarget = targets.hdrResolvedView;
            ca.loadOp = WGPULoadOp_Load;
            ca.storeOp = WGPUStoreOp_Store;
            WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            rd.label = sv("pookoo-resolve-opaque");
            rd.colorAttachmentCount = 1;
            rd.colorAttachments = &ca;
            WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &rd);
            wgpuRenderPassEncoderEnd(pass);
            wgpuRenderPassEncoderRelease(pass);
        }
        {
            WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            ca.view = targets.msaaColorView;
            ca.loadOp = WGPULoadOp_Load;
            ca.storeOp = WGPUStoreOp_Store;
            WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            rd.label = sv("pookoo-volumetric-clouds");
            rd.colorAttachmentCount = 1;
            rd.colorAttachments = &ca;
            WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &rd);
            wgpuRenderPassEncoderSetPipeline(pass, pipelines.cloud);
            wgpuRenderPassEncoderSetBindGroup(pass, 0, targets.cloudBindGroup, 0, nullptr);
            wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
            wgpuRenderPassEncoderEnd(pass);
            wgpuRenderPassEncoderRelease(pass);
        }
    }

    // 3b. Scene pass B: transparent labels onto the loaded MSAA target.
    {
        WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca.view = targets.msaaColorView;
        ca.resolveTarget = targets.hdrResolvedView;
        ca.loadOp = WGPULoadOp_Load;
        ca.storeOp = WGPUStoreOp_Store;
        WGPURenderPassDepthStencilAttachment da = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
        da.view = targets.depthView;
        da.depthLoadOp = WGPULoadOp_Load;
        da.depthStoreOp = WGPUStoreOp_Discard;
        da.depthClearValue = 1.0f;
        WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rd.label = sv("pookoo-scene-transparent");
        rd.colorAttachmentCount = 1;
        rd.colorAttachments = &ca;
        rd.depthStencilAttachment = &da;
        WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &rd);
        WGPURenderPipeline current = nullptr;
        for (const DrawItem& item : transparent) {
            MeshGpu& g = *item.gpu;
            if (g.pipeline != current) {
                current = g.pipeline;
                wgpuRenderPassEncoderSetPipeline(pass, current);
                wgpuRenderPassEncoderSetBindGroup(pass, 0, frameBindGroup, 0, nullptr);
            }
            wgpuRenderPassEncoderSetBindGroup(pass, 1, g.objectBindGroup, 0, nullptr);
            wgpuRenderPassEncoderSetVertexBuffer(pass, 0, g.positions, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetVertexBuffer(pass, 1, g.normals, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetVertexBuffer(pass, 2, g.uvs, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetVertexBuffer(pass, 3, g.tangents, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderSetIndexBuffer(pass, g.indexBuffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
            wgpuRenderPassEncoderDrawIndexed(pass, g.indexCount, 1, 0, 0, 0);
        }
        if (!fxSystems.empty()) {
            wgpuRenderPassEncoderSetPipeline(pass, pipelines.particle);
            wgpuRenderPassEncoderSetBindGroup(pass, 0, frameBindGroup, 0, nullptr);
            for (const FxGpu& fx : fxSystems) {
                wgpuRenderPassEncoderSetVertexBuffer(pass, 0, fx.buffer, 0, WGPU_WHOLE_SIZE);
                wgpuRenderPassEncoderDraw(pass, 6, uint32_t(fx.system->count), 0, 0);
            }
        }
        wgpuRenderPassEncoderEnd(pass);
        wgpuRenderPassEncoderRelease(pass);
    }

    // 4. Bloom chain.
    {
        WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca.view = targets.bloomViews[0];
        ca.clearValue.r = 0; ca.clearValue.g = 0; ca.clearValue.b = 0; ca.clearValue.a = 1;
        ca.loadOp = WGPULoadOp_Clear;
        ca.storeOp = WGPUStoreOp_Store;
        WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rd.colorAttachmentCount = 1;
        rd.colorAttachments = &ca;
        WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &rd);
        wgpuRenderPassEncoderSetPipeline(pass, pipelines.bloomPrefilter);
        wgpuRenderPassEncoderSetBindGroup(pass, 0, targets.bloomBindGroups[0], 0, nullptr);
        wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
        wgpuRenderPassEncoderEnd(pass);
        wgpuRenderPassEncoderRelease(pass);
        for (int i = 1; i < BLOOM_LEVELS; i++) {
            WGPURenderPassColorAttachment ca2 = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            ca2.view = targets.bloomViews[size_t(i)];
            ca2.clearValue.r = 0; ca2.clearValue.g = 0; ca2.clearValue.b = 0; ca2.clearValue.a = 1;
            ca2.loadOp = WGPULoadOp_Clear;
            ca2.storeOp = WGPUStoreOp_Store;
            WGPURenderPassDescriptor rd2 = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            rd2.colorAttachmentCount = 1;
            rd2.colorAttachments = &ca2;
            WGPURenderPassEncoder bp = wgpuCommandEncoderBeginRenderPass(encoder, &rd2);
            wgpuRenderPassEncoderSetPipeline(bp, pipelines.bloomDownsample);
            wgpuRenderPassEncoderSetBindGroup(bp, 0, targets.bloomBindGroups[size_t(i)], 0, nullptr);
            wgpuRenderPassEncoderDraw(bp, 3, 1, 0, 0);
            wgpuRenderPassEncoderEnd(bp);
            wgpuRenderPassEncoderRelease(bp);
        }
    }

    // 5. Composite to the swap chain.
    WGPUTextureView swapView = nullptr;
    WGPUSurfaceTexture st = WGPU_SURFACE_TEXTURE_INIT;
    wgpuSurfaceGetCurrentTexture(surface, &st);
    if (st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
        st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
        wgpuCommandEncoderRelease(encoder);
        return;
    }
    swapView = wgpuTextureCreateView(st.texture, nullptr);
    if (!swapView) {
        wgpuCommandEncoderRelease(encoder);
        return;
    }
    {
        WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca.view = swapView;
        ca.clearValue.r = 0; ca.clearValue.g = 0; ca.clearValue.b = 0; ca.clearValue.a = 1;
        ca.loadOp = WGPULoadOp_Clear;
        ca.storeOp = WGPUStoreOp_Store;
        WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rd.label = sv("pookoo-composite");
        rd.colorAttachmentCount = 1;
        rd.colorAttachments = &ca;
        WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &rd);
        wgpuRenderPassEncoderSetPipeline(pass, pipelines.composite);
        wgpuRenderPassEncoderSetBindGroup(pass, 0, targets.compositeBindGroup, 0, nullptr);
        wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
        if (uiVisible && uiBindGroup && pipelines.overlay) {
            wgpuRenderPassEncoderSetPipeline(pass, pipelines.overlay);
            wgpuRenderPassEncoderSetBindGroup(pass, 0, uiBindGroup, 0, nullptr);
            wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
        }
        wgpuRenderPassEncoderEnd(pass);
        wgpuRenderPassEncoderRelease(pass);
    }
    {
        WGPUCommandBufferDescriptor cbd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(encoder, &cbd);
        wgpuQueueSubmit(queue, 1, &cmd);
        wgpuCommandBufferRelease(cmd);
        wgpuCommandEncoderRelease(encoder);
    }
    wgpuTextureViewRelease(swapView);
    wgpuTextureRelease(st.texture);
    (void)camPos;
}

} // namespace pookoo
