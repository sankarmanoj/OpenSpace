#include "renderer_internal.hpp"

#include <cstdio>
#include <string>
#include <vector>

#include "shader_sources.hpp"

namespace pookoo {

using namespace render_detail;

namespace {

void onCompilationInfo(WGPUCompilationInfoRequestStatus status, WGPUCompilationInfo const* info, void*, void*) {
    if (status != WGPUCompilationInfoRequestStatus_Success || !info) return;
    for (size_t i = 0; i < info->messageCount; i++) {
        const WGPUCompilationMessage& m = info->messages[i];
        const char* kind = m.type == WGPUCompilationMessageType_Error ? "error"
                           : (m.type == WGPUCompilationMessageType_Warning ? "warning" : "info");
        printError(std::string("WGSL ") + kind + " at " + std::to_string(m.lineNum) + ":" +
                   std::to_string(m.linePos) + " — " + toStr(m.message));
    }
}

} // namespace

namespace render_detail {

WGPUStringView sv(const char* s) { return WGPUStringView{s, WGPU_STRLEN}; }

std::string toStr(WGPUStringView s) {
    if (!s.data) return {};
    if (s.length == WGPU_STRLEN) return std::string(s.data);
    return std::string(s.data, s.length);
}

void printError(const std::string& msg) {
    std::printf("[Pookoo] %s\n", msg.c_str());
    std::fflush(stdout);
}

WGPUShaderModule compileShader(WGPUDevice device, const char* label, const char* code) {
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code = sv(code);
    WGPUShaderModuleDescriptor desc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    desc.nextInChain = &wgsl.chain;
    desc.label = sv(label);
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(device, &desc);
    if (module) {
        WGPUCompilationInfoCallbackInfo ci = WGPU_COMPILATION_INFO_CALLBACK_INFO_INIT;
        ci.mode = WGPUCallbackMode_AllowSpontaneous;
        ci.callback = onCompilationInfo;
        wgpuShaderModuleGetCompilationInfo(module, ci);
    } else {
        printError(std::string("Shader module rejected: ") + label);
    }
    return module;
}

} // namespace render_detail

// ---------------------------------------------------------------------------
// Shader modules, samplers and layouts
// ---------------------------------------------------------------------------

void Renderer::Impl::compileShaders() {
    modules.sky = compileShader(device, "sky", shaders::kSkyWgsl);
    modules.cloud = compileShader(device, "cloud", shaders::kCloudWgsl);
    modules.envSource = compileShader(device, "env_source", shaders::kEnvSourceWgsl);
    modules.envFilter = compileShader(device, "env_filter", shaders::kEnvFilterWgsl);
    modules.materials = compileShader(device, "materials", shaders::kMaterialsWgsl);
    modules.shadow = compileShader(device, "shadow", shaders::kShadowWgsl);
    modules.particles = compileShader(device, "particles", shaders::kParticlesWgsl);
    modules.bloom = compileShader(device, "bloom", shaders::kBloomWgsl);
    modules.composite = compileShader(device, "composite", shaders::kCompositeWgsl);
    modules.overlay = compileShader(device, "overlay", shaders::kOverlayWgsl);
}

void Renderer::Impl::createSamplers() {
    {
        WGPUSamplerDescriptor d = WGPU_SAMPLER_DESCRIPTOR_INIT;
        d.label = sv("pookoo-linear-clamp");
        d.addressModeU = WGPUAddressMode_ClampToEdge;
        d.addressModeV = WGPUAddressMode_ClampToEdge;
        d.addressModeW = WGPUAddressMode_ClampToEdge;
        d.magFilter = WGPUFilterMode_Linear;
        d.minFilter = WGPUFilterMode_Linear;
        d.mipmapFilter = WGPUMipmapFilterMode_Linear;
        d.maxAnisotropy = 16;
        linearSampler = wgpuDeviceCreateSampler(device, &d);
    }
    {
        WGPUSamplerDescriptor d = WGPU_SAMPLER_DESCRIPTOR_INIT;
        d.label = sv("pookoo-shadow-compare");
        d.compare = WGPUCompareFunction_LessEqual;
        d.magFilter = WGPUFilterMode_Linear;
        d.minFilter = WGPUFilterMode_Linear;
        shadowSampler = wgpuDeviceCreateSampler(device, &d);
    }
    {
        WGPUSamplerDescriptor d = WGPU_SAMPLER_DESCRIPTOR_INIT;
        d.label = sv("pookoo-repeat-linear");
        d.addressModeU = WGPUAddressMode_Repeat;
        d.addressModeV = WGPUAddressMode_Repeat;
        d.addressModeW = WGPUAddressMode_Repeat;
        d.magFilter = WGPUFilterMode_Linear;
        d.minFilter = WGPUFilterMode_Linear;
        d.mipmapFilter = WGPUMipmapFilterMode_Linear;
        d.maxAnisotropy = 16;
        repeatSampler = wgpuDeviceCreateSampler(device, &d);
    }
}

WGPUBindGroupLayout Renderer::Impl::makeLayout(const char* label, const std::vector<WGPUBindGroupLayoutEntry>& entries) {
    WGPUBindGroupLayoutDescriptor d = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    d.label = sv(label);
    d.entryCount = entries.size();
    d.entries = entries.data();
    return wgpuDeviceCreateBindGroupLayout(device, &d);
}

WGPUPipelineLayout Renderer::Impl::makePipelineLayout(const char* label,
                                                       std::initializer_list<WGPUBindGroupLayout> layouts) {
    std::vector<WGPUBindGroupLayout> list(layouts);
    WGPUPipelineLayoutDescriptor d = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    d.label = sv(label);
    d.bindGroupLayoutCount = list.size();
    d.bindGroupLayouts = list.data();
    return wgpuDeviceCreatePipelineLayout(device, &d);
}

void Renderer::Impl::createLayouts() {
    const WGPUShaderStage VF = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
    const WGPUShaderStage F = WGPUShaderStage_Fragment;
    const WGPUShaderStage V = WGPUShaderStage_Vertex;

    frameLayout = makeLayout("pookoo-frame-layout", {
        uniformEntry(0, VF),
        textureEntry(1, F, WGPUTextureViewDimension_Cube),
        samplerEntry(2, VF, WGPUSamplerBindingType_Filtering),
        textureEntry(3, F, WGPUTextureViewDimension_Cube),
        depthTextureEntry(4),
        samplerEntry(5, F, WGPUSamplerBindingType_Comparison),
        textureEntry(6, F, WGPUTextureViewDimension_2D),
        textureEntry(7, F, WGPUTextureViewDimension_2D),
        samplerEntry(8, F, WGPUSamplerBindingType_Filtering),
        textureEntry(9, F, WGPUTextureViewDimension_2D),
    });
    objectLayout = makeLayout("pookoo-object-layout", {
        uniformEntry(0, VF),
        samplerEntry(1, VF, WGPUSamplerBindingType_Filtering),
        textureEntry(2, F, WGPUTextureViewDimension_2D),
        textureEntry(3, F, WGPUTextureViewDimension_2D),
        textureEntry(4, F, WGPUTextureViewDimension_2D),
        textureEntry(5, F, WGPUTextureViewDimension_2D),
    });
    shadowLayout = makeLayout("pookoo-shadow-layout", {uniformEntry(0, V)});
    envSourceLayout = makeLayout("pookoo-env-source-layout", {uniformEntry(0, F)});
    envFilterLayout = makeLayout("pookoo-env-filter-layout", {
        textureEntry(0, F, WGPUTextureViewDimension_Cube),
        samplerEntry(1, F, WGPUSamplerBindingType_Filtering),
        uniformEntry(2, F),
    });
    bloomLayout = makeLayout("pookoo-bloom-layout", {
        textureEntry(0, F, WGPUTextureViewDimension_2D),
        samplerEntry(1, F, WGPUSamplerBindingType_Filtering),
        uniformEntry(2, F),
    });
    cloudLayout = makeLayout("pookoo-cloud-layout", {
        textureEntry(0, F, WGPUTextureViewDimension_2D),
        textureEntry(1, F, WGPUTextureViewDimension_2D),
        samplerEntry(2, F, WGPUSamplerBindingType_Filtering),
        uniformEntry(3, F),
        textureEntry(4, F, WGPUTextureViewDimension_3D),
        samplerEntry(5, F, WGPUSamplerBindingType_Filtering),
    });
    std::vector<WGPUBindGroupLayoutEntry> compositeEntries;
    compositeEntries.push_back(textureEntry(0, F, WGPUTextureViewDimension_2D));
    compositeEntries.push_back(samplerEntry(1, F, WGPUSamplerBindingType_Filtering));
    compositeEntries.push_back(textureEntry(2, F, WGPUTextureViewDimension_2D));
    for (int i = 0; i < BLOOM_LEVELS; i++) {
        compositeEntries.push_back(textureEntry(uint32_t(3 + i), F, WGPUTextureViewDimension_2D));
    }
    compositeEntries.push_back(uniformEntry(uint32_t(3 + BLOOM_LEVELS), F));
    compositeLayout = makeLayout("pookoo-composite-layout", compositeEntries);
    uiLayout = makeLayout("pookoo-ui-layout", {
        textureEntry(0, F, WGPUTextureViewDimension_2D),
        samplerEntry(1, F, WGPUSamplerBindingType_Filtering),
    });

    mainPipelineLayout = makePipelineLayout("pookoo-main-pipeline-layout", {frameLayout, objectLayout});
    skyPipelineLayout = makePipelineLayout("pookoo-sky-pipeline-layout", {frameLayout});
    shadowPipelineLayout = makePipelineLayout("pookoo-shadow-pipeline-layout", {shadowLayout, objectLayout});
    envSourcePipelineLayout = makePipelineLayout("", {envSourceLayout});
    envFilterPipelineLayout = makePipelineLayout("", {envFilterLayout});
    bloomPipelineLayout = makePipelineLayout("", {bloomLayout});
    cloudPipelineLayout = makePipelineLayout("pookoo-cloud-pipeline-layout", {cloudLayout});
    compositePipelineLayout = makePipelineLayout("", {compositeLayout});
    uiPipelineLayout = makePipelineLayout("pookoo-ui-pipeline-layout", {uiLayout});
}

// ---------------------------------------------------------------------------
// Render pipelines
// ---------------------------------------------------------------------------

WGPURenderPipeline Renderer::Impl::makePipeline(const char* label, WGPUShaderModule vsModule, const char* vsEntry,
                                                WGPUShaderModule fsModule, const char* fsEntry,
                                                WGPUPipelineLayout layout,
                                                const WGPUVertexBufferLayout* buffers, size_t bufferCount,
                                                const WGPUColorTargetState* targets, size_t targetCount,
                                                WGPUTextureFormat depthFormat, bool depthWrite,
                                                WGPUCompareFunction depthCompare, uint32_t sampleCount,
                                                WGPUCullMode cull, int depthBias, float depthBiasSlope) {
    WGPUVertexState vertex = WGPU_VERTEX_STATE_INIT;
    vertex.module = vsModule;
    vertex.entryPoint = sv(vsEntry);
    vertex.bufferCount = bufferCount;
    vertex.buffers = buffers;

    WGPUPrimitiveState primitive = WGPU_PRIMITIVE_STATE_INIT;
    primitive.topology = WGPUPrimitiveTopology_TriangleList;
    primitive.frontFace = WGPUFrontFace_CCW;
    primitive.cullMode = cull;

    WGPUMultisampleState ms = WGPU_MULTISAMPLE_STATE_INIT;
    ms.count = sampleCount;
    ms.mask = 0xFFFFFFFFu;
    ms.alphaToCoverageEnabled = WGPU_FALSE;

    WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
    const bool hasDepth = depthFormat != WGPUTextureFormat_Undefined;
    if (hasDepth) {
        depth.format = depthFormat;
        depth.depthWriteEnabled = depthWrite ? WGPUOptionalBool_True : WGPUOptionalBool_False;
        depth.depthCompare = depthCompare;
        depth.depthBias = depthBias;
        depth.depthBiasSlopeScale = depthBiasSlope;
    }

    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    const bool hasFragment = fsModule != nullptr;
    if (hasFragment) {
        fragment.module = fsModule;
        fragment.entryPoint = sv(fsEntry);
        fragment.targetCount = targetCount;
        fragment.targets = targets;
    }

    WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.layout = layout;
    desc.vertex = vertex;
    desc.primitive = primitive;
    desc.depthStencil = hasDepth ? &depth : nullptr;
    desc.multisample = ms;
    desc.fragment = hasFragment ? &fragment : nullptr;
    WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(device, &desc);
    if (!p) printError(std::string("Pipeline failed: ") + label);
    return p;
}

WGPUVertexBufferLayout Renderer::Impl::vertexBufferLayout(uint32_t stride, WGPUVertexStepMode step,
                                                          const WGPUVertexAttribute* attrs, size_t count) {
    WGPUVertexBufferLayout l = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    l.arrayStride = stride;
    l.stepMode = step;
    l.attributeCount = count;
    l.attributes = attrs;
    return l;
}

void Renderer::Impl::createPipelines() {
    const WGPUShaderStage dummyStage = WGPUShaderStage_None;
    (void)dummyStage;

    // Static vertex attribute tables.
    static WGPUVertexAttribute posAttr = WGPU_VERTEX_ATTRIBUTE_INIT;
    posAttr.format = WGPUVertexFormat_Float32x3; posAttr.offset = 0; posAttr.shaderLocation = 0;
    static WGPUVertexAttribute nrmAttr = WGPU_VERTEX_ATTRIBUTE_INIT;
    nrmAttr.format = WGPUVertexFormat_Float32x3; nrmAttr.offset = 0; nrmAttr.shaderLocation = 1;
    static WGPUVertexAttribute uvAttr = WGPU_VERTEX_ATTRIBUTE_INIT;
    uvAttr.format = WGPUVertexFormat_Float32x2; uvAttr.offset = 0; uvAttr.shaderLocation = 2;
    static WGPUVertexAttribute tanAttr = WGPU_VERTEX_ATTRIBUTE_INIT;
    tanAttr.format = WGPUVertexFormat_Float32x4; tanAttr.offset = 0; tanAttr.shaderLocation = 3;

    static WGPUVertexBufferLayout baseBuffers[4];
    baseBuffers[0] = vertexBufferLayout(12, WGPUVertexStepMode_Vertex, &posAttr, 1);
    baseBuffers[1] = vertexBufferLayout(12, WGPUVertexStepMode_Vertex, &nrmAttr, 1);
    baseBuffers[2] = vertexBufferLayout(8, WGPUVertexStepMode_Vertex, &uvAttr, 1);
    baseBuffers[3] = vertexBufferLayout(16, WGPUVertexStepMode_Vertex, &tanAttr, 1);

    static WGPUVertexAttribute instAttrs[5];
    instAttrs[0] = WGPU_VERTEX_ATTRIBUTE_INIT; instAttrs[0].format = WGPUVertexFormat_Float32x3; instAttrs[0].offset = 0; instAttrs[0].shaderLocation = 4;
    instAttrs[1] = WGPU_VERTEX_ATTRIBUTE_INIT; instAttrs[1].format = WGPUVertexFormat_Float32x3; instAttrs[1].offset = 12; instAttrs[1].shaderLocation = 5;
    instAttrs[2] = WGPU_VERTEX_ATTRIBUTE_INIT; instAttrs[2].format = WGPUVertexFormat_Float32x4; instAttrs[2].offset = 24; instAttrs[2].shaderLocation = 6;
    instAttrs[3] = WGPU_VERTEX_ATTRIBUTE_INIT; instAttrs[3].format = WGPUVertexFormat_Float32x4; instAttrs[3].offset = 40; instAttrs[3].shaderLocation = 7;
    instAttrs[4] = WGPU_VERTEX_ATTRIBUTE_INIT; instAttrs[4].format = WGPUVertexFormat_Float32x4; instAttrs[4].offset = 56; instAttrs[4].shaderLocation = 8;
    static WGPUVertexBufferLayout instLayout =
        vertexBufferLayout(72, WGPUVertexStepMode_Instance, instAttrs, 5);

    WGPUColorTargetState opaqueTargets[2];
    opaqueTargets[0] = WGPU_COLOR_TARGET_STATE_INIT;
    opaqueTargets[0].format = WGPUTextureFormat_RGBA16Float;
    opaqueTargets[0].writeMask = WGPUColorWriteMask_All;
    opaqueTargets[1] = WGPU_COLOR_TARGET_STATE_INIT;
    opaqueTargets[1].format = WGPUTextureFormat_R16Float;
    opaqueTargets[1].writeMask = WGPUColorWriteMask_All;

    auto opaque = [&](const char* label, const char* fsEntry, WGPUCullMode cull) {
        return makePipeline(label, modules.materials, "vs_main", modules.materials, fsEntry,
                            mainPipelineLayout, baseBuffers, 4, opaqueTargets, 2,
                            SHADOW_FORMAT, true, WGPUCompareFunction_Less, SAMPLES, cull);
    };
    pipelines.pbr = opaque("pookoo-pbr", "fs_pbr", WGPUCullMode_Back);
    pipelines.pbrDouble = opaque("pookoo-pbr-double", "fs_pbr", WGPUCullMode_None);
    pipelines.foliage = opaque("pookoo-foliage", "fs_foliage", WGPUCullMode_None);
    pipelines.terrain = opaque("pookoo-terrain", "fs_terrain", WGPUCullMode_Back);
    pipelines.pad = opaque("pookoo-pad", "fs_pad", WGPUCullMode_Back);
    pipelines.water = opaque("pookoo-water", "fs_water", WGPUCullMode_Back);
    pipelines.planet = opaque("pookoo-planet", "fs_planet", WGPUCullMode_Back);

    // Additive transparent flame and atmosphere.
    WGPUBlendComponent addColor = WGPU_BLEND_COMPONENT_INIT;
    addColor.operation = WGPUBlendOperation_Add;
    addColor.srcFactor = WGPUBlendFactor_SrcAlpha;
    addColor.dstFactor = WGPUBlendFactor_One;
    WGPUBlendComponent addAlpha = WGPU_BLEND_COMPONENT_INIT;
    addAlpha.operation = WGPUBlendOperation_Add;
    addAlpha.srcFactor = WGPUBlendFactor_One;
    addAlpha.dstFactor = WGPUBlendFactor_One;
    WGPUBlendState addBlend = WGPU_BLEND_STATE_INIT;
    addBlend.color = addColor;
    addBlend.alpha = addAlpha;

    WGPUColorTargetState additiveTarget = WGPU_COLOR_TARGET_STATE_INIT;
    additiveTarget.format = WGPUTextureFormat_RGBA16Float;
    additiveTarget.blend = &addBlend;
    additiveTarget.writeMask = WGPUColorWriteMask_All;

    auto additive = [&](const char* label, const char* fsEntry, WGPUCullMode cull) {
        return makePipeline(label, modules.materials, "vs_main", modules.materials, fsEntry,
                            mainPipelineLayout, baseBuffers, 4, &additiveTarget, 1,
                            SHADOW_FORMAT, false, WGPUCompareFunction_LessEqual, SAMPLES, cull);
    };
    pipelines.atmosphere = additive("pookoo-atmosphere", "fs_atmosphere", WGPUCullMode_Back);
    pipelines.flame = additive("pookoo-flame", "fs_flame", WGPUCullMode_None);
    pipelines.plume = additive("pookoo-plume", "fs_plume", WGPUCullMode_None);

    WGPUColorTargetState singleHdr = WGPU_COLOR_TARGET_STATE_INIT;
    singleHdr.format = WGPUTextureFormat_RGBA16Float;
    singleHdr.writeMask = WGPUColorWriteMask_All;
    pipelines.pbrTransparent = makePipeline("pookoo-pbr-transparent",
        modules.materials, "vs_main", modules.materials, "fs_pbr_forward",
        mainPipelineLayout, baseBuffers, 4, &singleHdr, 1,
        SHADOW_FORMAT, false, WGPUCompareFunction_LessEqual, SAMPLES, WGPUCullMode_None);

    // Sky.
    pipelines.sky = makePipeline("pookoo-sky", modules.sky, "vs_sky", modules.sky, "fs_sky",
        skyPipelineLayout, nullptr, 0, opaqueTargets, 2,
        SHADOW_FORMAT, false, WGPUCompareFunction_Always, SAMPLES, WGPUCullMode_None);

    // Volumetric cloud layer: composites into the opaque MSAA colour target
    // after the colour resolve and before transparent particles.
    pipelines.cloud = makePipeline("pookoo-cloud", modules.cloud, "vs_cloud", modules.cloud, "fs_cloud",
        cloudPipelineLayout, nullptr, 0, &singleHdr, 1,
        WGPUTextureFormat_Undefined, false, WGPUCompareFunction_Always, SAMPLES, WGPUCullMode_None);

    // Shadow depth pass.
    pipelines.shadow = makePipeline("pookoo-shadow", modules.shadow, "vs_shadow", nullptr, "",
        shadowPipelineLayout, baseBuffers, 1, nullptr, 0,
        SHADOW_FORMAT, true, WGPUCompareFunction_Less, 1, WGPUCullMode_Back, 2, 2.0f);

    // IBL bake passes.
    WGPUColorTargetState hdrOne = singleHdr;
    pipelines.envSource = makePipeline("pookoo-env-source", modules.envSource, "vs_env",
        modules.envSource, "fs_env", envSourcePipelineLayout, nullptr, 0, &hdrOne, 1,
        WGPUTextureFormat_Undefined, false, WGPUCompareFunction_Always, 1, WGPUCullMode_None);
    pipelines.envPrefilter = makePipeline("pookoo-env-prefilter", modules.envFilter, "vs_filter",
        modules.envFilter, "fs_prefilter", envFilterPipelineLayout, nullptr, 0, &hdrOne, 1,
        WGPUTextureFormat_Undefined, false, WGPUCompareFunction_Always, 1, WGPUCullMode_None);
    pipelines.envIrradiance = makePipeline("pookoo-env-irradiance", modules.envFilter, "vs_filter",
        modules.envFilter, "fs_irradiance", envFilterPipelineLayout, nullptr, 0, &hdrOne, 1,
        WGPUTextureFormat_Undefined, false, WGPUCompareFunction_Always, 1, WGPUCullMode_None);

    // Bloom.
    pipelines.bloomPrefilter = makePipeline("pookoo-bloom-prefilter", modules.bloom, "vs_bloom",
        modules.bloom, "fs_prefilter", bloomPipelineLayout, nullptr, 0, &hdrOne, 1,
        WGPUTextureFormat_Undefined, false, WGPUCompareFunction_Always, 1, WGPUCullMode_None);
    pipelines.bloomDownsample = makePipeline("pookoo-bloom-downsample", modules.bloom, "vs_bloom",
        modules.bloom, "fs_downsample", bloomPipelineLayout, nullptr, 0, &hdrOne, 1,
        WGPUTextureFormat_Undefined, false, WGPUCompareFunction_Always, 1, WGPUCullMode_None);

    // Composite to the swap chain.
    WGPUColorTargetState finalTarget = WGPU_COLOR_TARGET_STATE_INIT;
    finalTarget.format = format;
    finalTarget.writeMask = WGPUColorWriteMask_All;
    pipelines.composite = makePipeline("pookoo-composite", modules.composite, "vs_composite",
        modules.composite, "fs_composite", compositePipelineLayout, nullptr, 0, &finalTarget, 1,
        WGPUTextureFormat_Undefined, false, WGPUCompareFunction_Always, 1, WGPUCullMode_None);

    // In-engine HUD overlay, blended over the finished composite.
    WGPUBlendComponent uiColor = WGPU_BLEND_COMPONENT_INIT;
    uiColor.operation = WGPUBlendOperation_Add;
    uiColor.srcFactor = WGPUBlendFactor_SrcAlpha;
    uiColor.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
    WGPUBlendComponent uiAlpha = WGPU_BLEND_COMPONENT_INIT;
    uiAlpha.operation = WGPUBlendOperation_Add;
    uiAlpha.srcFactor = WGPUBlendFactor_One;
    uiAlpha.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
    WGPUBlendState uiBlend = WGPU_BLEND_STATE_INIT;
    uiBlend.color = uiColor;
    uiBlend.alpha = uiAlpha;
    WGPUColorTargetState uiTarget = finalTarget;
    uiTarget.blend = &uiBlend;
    pipelines.overlay = makePipeline("pookoo-ui-overlay", modules.overlay, "vs_overlay",
        modules.overlay, "fs_overlay", uiPipelineLayout, nullptr, 0, &uiTarget, 1,
        WGPUTextureFormat_Undefined, false, WGPUCompareFunction_Always, 1, WGPUCullMode_None);

    // Soft particles.
    WGPUBlendComponent alphaColor = WGPU_BLEND_COMPONENT_INIT;
    alphaColor.operation = WGPUBlendOperation_Add;
    alphaColor.srcFactor = WGPUBlendFactor_SrcAlpha;
    alphaColor.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
    WGPUBlendComponent alphaAlpha = WGPU_BLEND_COMPONENT_INIT;
    alphaAlpha.operation = WGPUBlendOperation_Add;
    alphaAlpha.srcFactor = WGPUBlendFactor_One;
    alphaAlpha.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
    WGPUBlendState particleBlend = WGPU_BLEND_STATE_INIT;
    particleBlend.color = alphaColor;
    particleBlend.alpha = alphaAlpha;
    WGPUColorTargetState particleTarget = WGPU_COLOR_TARGET_STATE_INIT;
    particleTarget.format = WGPUTextureFormat_RGBA16Float;
    particleTarget.blend = &particleBlend;
    particleTarget.writeMask = WGPUColorWriteMask_All;
    pipelines.particle = makePipeline("pookoo-particles", modules.particles, "vs_particle",
        modules.particles, "fs_particle", skyPipelineLayout, &instLayout, 1, &particleTarget, 1,
        SHADOW_FORMAT, false, WGPUCompareFunction_LessEqual, SAMPLES, WGPUCullMode_None);
}

} // namespace pookoo
