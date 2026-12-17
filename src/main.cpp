#include <webgpu/webgpu.h>

#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "math.hpp"
#include "world.hpp"
#include "ocean.hpp"
#include "shaders_embed.hpp"

namespace {

using namespace aether;

// ---------------------------------------------------------------------------
// GPU data layouts (must match the WGSL structs byte for byte)
// ---------------------------------------------------------------------------

struct FrameUbo {
    float viewProj[16];
    Vec4 camPosTime;
    Vec4 camRightTan;
    Vec4 camUpAspect;
    Vec4 camFwd;
    Vec4 sunDirInt;
    Vec4 sunColorMode;
    Vec4 ambient;
    Vec4 flashFade;
    Vec4 warp;
};
static_assert(sizeof(FrameUbo) == 208, "FrameUbo size");

struct ObjUbo {
    float model[16];
    Vec4 colorA;
    Vec4 colorB;
    Vec4 params;
    Vec4 params2;
};
static_assert(sizeof(ObjUbo) == 128, "ObjUbo size");

struct PostUbo {
    Vec4 params;
    Vec4 screen;
    Vec4 sun;
    Vec4 flash;
};
static_assert(sizeof(PostUbo) == 64, "PostUbo size");

enum ObjId {
    OBJ_PLANET_A = 0,
    OBJ_RING_A,
    OBJ_ROCKS_A0, OBJ_ROCKS_A1, OBJ_ROCKS_A2, OBJ_ROCKS_A3,
    OBJ_CRYSTALS_A,
    OBJ_GATE_A,
    OBJ_ENERGY_A,
    OBJ_PLANET_B,
    OBJ_RING_B,
    OBJ_OCEAN_B,
    OBJ_ROCKS_B0, OBJ_ROCKS_B1, OBJ_ROCKS_B2, OBJ_ROCKS_B3,
    OBJ_CRYSTALS_B,
    OBJ_GATE_B,
    OBJ_ENERGY_B,
    OBJ_PARTICLES_A,
    OBJ_PARTICLES_B,
    OBJ_BOAT_A,
    OBJ_BOAT_B,
    OBJ_WAKE,
    OBJ_SPRAY,
    OBJ_COUNT
};

constexpr int kMaxBloom = 6;
constexpr int kParticleCountA = 1200;
constexpr int kParticleCountB = 1350;
constexpr int kWakeSamples = 72;
constexpr uint32_t kWakeMaxVerts = static_cast<uint32_t>(kWakeSamples - 1) * 6;
constexpr int kSprayPerBoat = 96;
constexpr uint32_t kSprayMaxVerts = static_cast<uint32_t>(kSprayPerBoat) * 2u * 6u;
constexpr float kBoatScale = 1.60f;

struct MeshBuf {
    WGPUBuffer buffer = nullptr;
    uint32_t verts = 0;
};

struct InstBuf {
    WGPUBuffer buffer = nullptr;
    uint32_t count = 0;
};

struct Targets {
    uint32_t width = 0, height = 0;
    WGPUTexture msaa = nullptr, hdr = nullptr, depth = nullptr;
    WGPUTextureView msaaView = nullptr, hdrView = nullptr, depthView = nullptr;
    WGPUTexture bloomTex[kMaxBloom] = {};
    WGPUTextureView bloomViews[kMaxBloom] = {};
    uint32_t bloomCount = 0;
    WGPUBindGroup prefilterBG = nullptr;
    WGPUBindGroup downBG[kMaxBloom] = {};
    WGPUBindGroup upBG[kMaxBloom] = {};
    WGPUBindGroup compositeBG = nullptr;
};

struct Gpu {
    WGPUInstance instance = nullptr;
    WGPUAdapter adapter = nullptr;
    WGPUDevice device = nullptr;
    WGPUQueue queue = nullptr;
    WGPUSurface surface = nullptr;
    WGPUTextureFormat surfaceFormat = WGPUTextureFormat_BGRA8Unorm;
    bool deviceReady = false;
    bool initialized = false;

    WGPUBindGroupLayout frameBGL = nullptr;
    WGPUBindGroupLayout objectBGL = nullptr;
    WGPUBindGroupLayout bloomBGL = nullptr;
    WGPUBindGroupLayout compositeBGL = nullptr;
    WGPUPipelineLayout skyLayout = nullptr;
    WGPUPipelineLayout sceneLayout = nullptr;
    WGPUPipelineLayout bloomLayout = nullptr;
    WGPUPipelineLayout compositeLayout = nullptr;
    WGPUSampler sampler = nullptr;

    WGPURenderPipeline skyPipeline = nullptr;
    WGPURenderPipeline warpPipeline = nullptr;
    WGPURenderPipeline planetPipeline = nullptr;
    WGPURenderPipeline ringPipeline = nullptr;
    WGPURenderPipeline rockPipeline = nullptr;
    WGPURenderPipeline crystalPipeline = nullptr;
    WGPURenderPipeline gatePipeline = nullptr;
    WGPURenderPipeline energyPipeline = nullptr;
    WGPURenderPipeline oceanPipeline = nullptr;
    WGPURenderPipeline particlePipeline = nullptr;
    WGPURenderPipeline boatPipeline = nullptr;
    WGPURenderPipeline wakePipeline = nullptr;
    WGPURenderPipeline sprayPipeline = nullptr;
    WGPURenderPipeline bloomPrefilterPipeline = nullptr;
    WGPURenderPipeline bloomDownPipeline = nullptr;
    WGPURenderPipeline bloomUpPipeline = nullptr;
    WGPURenderPipeline compositePipeline = nullptr;

    MeshBuf planet, ring, ocean, boat, gate, crystal, quad;
    MeshBuf rocks[4];
    InstBuf rockInstA[4];
    InstBuf rockInstB[4];
    InstBuf crystalInstA;
    InstBuf crystalInstB;

    WGPUBuffer frameBuffer = nullptr;
    WGPUBindGroup frameBG = nullptr;
    WGPUBuffer objectBuffers[OBJ_COUNT] = {};
    WGPUBindGroup objectBGs[OBJ_COUNT] = {};
    WGPUBuffer postBuffer = nullptr;

    WGPUBuffer wakeBufferA = nullptr, wakeBufferB = nullptr, sprayBuffer = nullptr;
    uint32_t wakeVertsA = 0, wakeVertsB = 0, sprayVerts = 0;

    Targets tg;
    uint32_t width = 0, height = 0;
    int pendingW = 0, pendingH = 0;
};

World* g_world = nullptr;
Gpu g_gpu;

// Timeline / interaction state.
double g_lastMs = 0.0;
float g_time = 0.0f;
float g_speed = 1.0f;
bool g_paused = false;
float g_flash = 1.0f;
float g_fps = 0.0f;
float g_lookYaw = 0.0f, g_lookPitch = 0.0f;
float g_lookTargetYaw = 0.0f, g_lookTargetPitch = 0.0f;
bool g_lookHeld = false;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

inline WGPUStringView sv(const char* s) { return WGPUStringView{s, WGPU_STRLEN}; }

std::string toStr(WGPUStringView s) {
    if (!s.data) return {};
    if (s.length == WGPU_STRLEN) return std::string(s.data);
    return std::string(s.data, s.length);
}

void consoleError(const std::string& msg) {
    std::printf("[webgpu] %s\n", msg.c_str());
    EM_ASM({ console.error(UTF8ToString($0)); }, msg.c_str());
}

void reportError(const std::string& msg) {
    std::printf("[error] %s\n", msg.c_str());
    EM_ASM({
        if (window.__aetherOnError) window.__aetherOnError(UTF8ToString($0));
    }, msg.c_str());
}

void reportReady() {
    EM_ASM({
        if (window.__aetherOnReady) window.__aetherOnReady();
    });
}

int computeAct(float t) {
    if (t < T_DRIFT_END) return 0;
    if (t < T_RING_END) return 1;
    if (t < T_GATE_END) return 2;
    if (t < T_WARP_A_END) return 3;
    if (t < T_NYX_END) return 4;
    return 5;
}

// ---------------------------------------------------------------------------
// WebGPU callback plumbing
// ---------------------------------------------------------------------------

void onUncapturedError(WGPUDevice const*, WGPUErrorType type, WGPUStringView message, void*, void*) {
    const char* kind = "error";
    if (type == WGPUErrorType_Validation) kind = "validation";
    else if (type == WGPUErrorType_OutOfMemory) kind = "out-of-memory";
    else if (type == WGPUErrorType_Internal) kind = "internal";
    consoleError(std::string("uncaptured ") + kind + ": " + toStr(message));
}

void onDeviceLost(WGPUDevice const*, WGPUDeviceLostReason reason, WGPUStringView message, void*, void*) {
    if (reason == WGPUDeviceLostReason_Destroyed) return;
    std::string m = "GPU device lost: " + toStr(message);
    consoleError(m);
    reportError("The graphics device was lost. Please reload the page.");
}

void onCompilationInfo(WGPUCompilationInfoRequestStatus status, WGPUCompilationInfo const* info, void*, void*) {
    if (status != WGPUCompilationInfoRequestStatus_Success || !info) return;
    for (size_t i = 0; i < info->messageCount; ++i) {
        const WGPUCompilationMessage& m = info->messages[i];
        const char* kind = "info";
        if (m.type == WGPUCompilationMessageType_Error) kind = "error";
        else if (m.type == WGPUCompilationMessageType_Warning) kind = "warning";
        char line[64];
        std::snprintf(line, sizeof(line), "line %llu:%llu", static_cast<unsigned long long>(m.lineNum),
                      static_cast<unsigned long long>(m.linePos));
        consoleError(std::string("WGSL ") + kind + " (" + line + "): " + toStr(m.message));
    }
}

struct DescBuf {
    WGPUVertexAttribute base[4];
    WGPUVertexAttribute inst[6];
    WGPUVertexBufferLayout baseLayout;
    WGPUVertexBufferLayout instLayout;

    DescBuf() {
        const WGPUVertexFormat f3 = WGPUVertexFormat_Float32x3;
        const WGPUVertexFormat f2 = WGPUVertexFormat_Float32x2;
        const WGPUVertexFormat f4 = WGPUVertexFormat_Float32x4;
        base[0] = WGPU_VERTEX_ATTRIBUTE_INIT; base[0].format = f3; base[0].offset = 0; base[0].shaderLocation = 0;
        base[1] = WGPU_VERTEX_ATTRIBUTE_INIT; base[1].format = f3; base[1].offset = 12; base[1].shaderLocation = 1;
        base[2] = WGPU_VERTEX_ATTRIBUTE_INIT; base[2].format = f2; base[2].offset = 24; base[2].shaderLocation = 2;
        base[3] = WGPU_VERTEX_ATTRIBUTE_INIT; base[3].format = f4; base[3].offset = 32; base[3].shaderLocation = 3;
        for (int i = 0; i < 4; ++i) {
            inst[i] = WGPU_VERTEX_ATTRIBUTE_INIT;
            inst[i].format = f4;
            inst[i].offset = static_cast<uint64_t>(i * 16);
            inst[i].shaderLocation = static_cast<uint32_t>(4 + i);
        }
        inst[4] = WGPU_VERTEX_ATTRIBUTE_INIT; inst[4].format = f4; inst[4].offset = 64; inst[4].shaderLocation = 8;
        inst[5] = WGPU_VERTEX_ATTRIBUTE_INIT; inst[5].format = f4; inst[5].offset = 80; inst[5].shaderLocation = 9;

        baseLayout = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
        baseLayout.stepMode = WGPUVertexStepMode_Vertex;
        baseLayout.arrayStride = sizeof(Vertex);
        baseLayout.attributeCount = 4;
        baseLayout.attributes = base;

        instLayout = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
        instLayout.stepMode = WGPUVertexStepMode_Instance;
        instLayout.arrayStride = sizeof(Instance);
        instLayout.attributeCount = 6;
        instLayout.attributes = inst;
    }
};

WGPUTextureFormat pickSurfaceFormat(WGPUAdapter adapter) {
    WGPUTextureFormat chosen = WGPUTextureFormat_BGRA8Unorm;
    WGPUSurfaceCapabilities caps = WGPU_SURFACE_CAPABILITIES_INIT;
    if (wgpuSurfaceGetCapabilities(g_gpu.surface, adapter, &caps) == WGPUStatus_Success) {
        bool found = false;
        for (size_t i = 0; i < caps.formatCount; ++i) {
            if (caps.formats[i] == WGPUTextureFormat_BGRA8Unorm) { chosen = caps.formats[i]; found = true; break; }
        }
        if (!found) {
            for (size_t i = 0; i < caps.formatCount; ++i) {
                if (caps.formats[i] == WGPUTextureFormat_RGBA8Unorm) { chosen = caps.formats[i]; found = true; break; }
            }
        }
        if (!found && caps.formatCount > 0) chosen = caps.formats[0];
        wgpuSurfaceCapabilitiesFreeMembers(caps);
    }
    return chosen;
}

// ---------------------------------------------------------------------------
// Resource creation helpers
// ---------------------------------------------------------------------------

WGPUBuffer createBufferWithData(const void* data, uint64_t size, WGPUBufferUsage usage, const char* label) {
    WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.usage = usage;
    desc.size = size;
    desc.mappedAtCreation = WGPU_TRUE;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(g_gpu.device, &desc);
    if (!buffer) {
        reportError(std::string("Could not allocate GPU buffer: ") + label);
        return nullptr;
    }
    if (data && size > 0) {
        void* dst = wgpuBufferGetMappedRange(buffer, 0, size);
        if (dst) std::memcpy(dst, data, size);
    }
    wgpuBufferUnmap(buffer);
    return buffer;
}

WGPUBuffer createEmptyBuffer(uint64_t size, WGPUBufferUsage usage, const char* label) {
    WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.usage = usage;
    desc.size = size;
    desc.mappedAtCreation = WGPU_FALSE;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(g_gpu.device, &desc);
    if (!buffer) reportError(std::string("Could not allocate GPU buffer: ") + label);
    return buffer;
}

MeshBuf uploadMesh(const Mesh& mesh, const char* label) {
    MeshBuf result;
    if (mesh.v.empty()) return result;
    const uint64_t bytes = static_cast<uint64_t>(mesh.v.size()) * sizeof(Vertex);
    result.buffer = createBufferWithData(mesh.v.data(), bytes, WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst, label);
    result.verts = static_cast<uint32_t>(mesh.v.size());
    return result;
}

InstBuf uploadInstances(const std::vector<Instance>& instances, const char* label) {
    InstBuf result;
    if (instances.empty()) return result;
    const uint64_t bytes = static_cast<uint64_t>(instances.size()) * sizeof(Instance);
    result.buffer = createBufferWithData(instances.data(), bytes, WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst, label);
    result.count = static_cast<uint32_t>(instances.size());
    return result;
}

WGPUBindGroupLayout createBGL(const char* label, const WGPUBindGroupLayoutEntry* entries, size_t count) {
    WGPUBindGroupLayoutDescriptor desc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.entryCount = count;
    desc.entries = entries;
    return wgpuDeviceCreateBindGroupLayout(g_gpu.device, &desc);
}

WGPUBindGroupLayoutEntry uniformEntry(uint32_t binding, WGPUShaderStage visibility) {
    WGPUBindGroupLayoutEntry e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    e.binding = binding;
    e.visibility = visibility;
    e.buffer.type = WGPUBufferBindingType_Uniform;
    e.buffer.hasDynamicOffset = WGPU_FALSE;
    e.buffer.minBindingSize = 0;
    return e;
}

WGPUBindGroupLayoutEntry textureEntry(uint32_t binding) {
    WGPUBindGroupLayoutEntry e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    e.binding = binding;
    e.visibility = WGPUShaderStage_Fragment;
    e.texture.sampleType = WGPUTextureSampleType_Float;
    e.texture.viewDimension = WGPUTextureViewDimension_2D;
    e.texture.multisampled = WGPU_FALSE;
    return e;
}

WGPUBindGroupLayoutEntry samplerEntry(uint32_t binding) {
    WGPUBindGroupLayoutEntry e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    e.binding = binding;
    e.visibility = WGPUShaderStage_Fragment;
    e.sampler.type = WGPUSamplerBindingType_Filtering;
    return e;
}

WGPUBindGroup createUniformBG(WGPUBindGroupLayout layout, WGPUBuffer buffer, uint64_t size, const char* label) {
    WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
    entry.binding = 0;
    entry.buffer = buffer;
    entry.offset = 0;
    entry.size = size;
    WGPUBindGroupDescriptor desc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.layout = layout;
    desc.entryCount = 1;
    desc.entries = &entry;
    return wgpuDeviceCreateBindGroup(g_gpu.device, &desc);
}

WGPUBindGroup createSceneBG(int objId) {
    uint64_t size = sizeof(ObjUbo);
    return createUniformBG(g_gpu.objectBGL, g_gpu.objectBuffers[objId], size, "object bind group");
}

WGPUBindGroup createTextureBG(WGPUBindGroupLayout layout, WGPUTextureView view, const char* label) {
    WGPUBindGroupEntry entries[2];
    entries[0] = WGPU_BIND_GROUP_ENTRY_INIT;
    entries[0].binding = 0;
    entries[0].textureView = view;
    entries[1] = WGPU_BIND_GROUP_ENTRY_INIT;
    entries[1].binding = 1;
    entries[1].sampler = g_gpu.sampler;
    WGPUBindGroupDescriptor desc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.layout = layout;
    desc.entryCount = 2;
    desc.entries = entries;
    return wgpuDeviceCreateBindGroup(g_gpu.device, &desc);
}

WGPUTexture createTexture(uint32_t w, uint32_t h, WGPUTextureFormat format, WGPUTextureUsage usage,
                          uint32_t sampleCount, const char* label) {
    WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.usage = usage;
    desc.dimension = WGPUTextureDimension_2D;
    desc.size = WGPU_EXTENT_3D_INIT;
    desc.size.width = w;
    desc.size.height = h;
    desc.size.depthOrArrayLayers = 1;
    desc.format = format;
    desc.mipLevelCount = 1;
    desc.sampleCount = sampleCount;
    WGPUTexture tex = wgpuDeviceCreateTexture(g_gpu.device, &desc);
    if (!tex) reportError(std::string("Could not allocate texture: ") + label);
    return tex;
}

WGPUTextureView createView(WGPUTexture tex) {
    return tex ? wgpuTextureCreateView(tex, nullptr) : nullptr;
}

WGPURenderPipeline makePipeline(const char* label, WGPUShaderModule module, const char* vsEntry, const char* fsEntry,
                                WGPUPipelineLayout layout, const WGPUVertexBufferLayout* buffers, size_t bufferCount,
                                WGPUTextureFormat targetFormat, WGPUTextureFormat depthFormat, bool depthWrite,
                                WGPUCompareFunction depthCompare, uint32_t sampleCount, const WGPUBlendState* blend,
                                WGPUCullMode cull) {
    WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
    target.format = targetFormat;
    target.blend = blend;
    target.writeMask = WGPUColorWriteMask_All;

    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = module;
    fragment.entryPoint = sv(fsEntry);
    fragment.targetCount = 1;
    fragment.targets = &target;

    WGPUVertexState vertex = WGPU_VERTEX_STATE_INIT;
    vertex.module = module;
    vertex.entryPoint = sv(vsEntry);
    vertex.bufferCount = bufferCount;
    vertex.buffers = buffers;

    WGPUPrimitiveState primitive = WGPU_PRIMITIVE_STATE_INIT;
    primitive.topology = WGPUPrimitiveTopology_TriangleList;
    primitive.frontFace = WGPUFrontFace_CCW;
    primitive.cullMode = cull;

    WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
    bool hasDepth = depthFormat != WGPUTextureFormat_Undefined;
    if (hasDepth) {
        depth.format = depthFormat;
        depth.depthWriteEnabled = depthWrite ? WGPUOptionalBool_True : WGPUOptionalBool_False;
        depth.depthCompare = depthCompare;
    }

    WGPUMultisampleState ms = WGPU_MULTISAMPLE_STATE_INIT;
    ms.count = sampleCount;
    ms.mask = 0xFFFFFFFFu;
    ms.alphaToCoverageEnabled = WGPU_FALSE;

    WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.layout = layout;
    desc.vertex = vertex;
    desc.primitive = primitive;
    desc.depthStencil = hasDepth ? &depth : nullptr;
    desc.multisample = ms;
    desc.fragment = &fragment;
    return wgpuDeviceCreateRenderPipeline(g_gpu.device, &desc);
}

} // namespace

namespace {

// ---------------------------------------------------------------------------
// Render targets + surface configuration
// ---------------------------------------------------------------------------

void releaseTargets() {
    Targets& t = g_gpu.tg;
    if (t.prefilterBG) { wgpuBindGroupRelease(t.prefilterBG); t.prefilterBG = nullptr; }
    for (int i = 0; i < kMaxBloom; ++i) {
        if (t.downBG[i]) { wgpuBindGroupRelease(t.downBG[i]); t.downBG[i] = nullptr; }
        if (t.upBG[i]) { wgpuBindGroupRelease(t.upBG[i]); t.upBG[i] = nullptr; }
    }
    if (t.compositeBG) { wgpuBindGroupRelease(t.compositeBG); t.compositeBG = nullptr; }
    if (t.msaaView) { wgpuTextureViewRelease(t.msaaView); t.msaaView = nullptr; }
    if (t.hdrView) { wgpuTextureViewRelease(t.hdrView); t.hdrView = nullptr; }
    if (t.depthView) { wgpuTextureViewRelease(t.depthView); t.depthView = nullptr; }
    if (t.msaa) { wgpuTextureRelease(t.msaa); t.msaa = nullptr; }
    if (t.hdr) { wgpuTextureRelease(t.hdr); t.hdr = nullptr; }
    if (t.depth) { wgpuTextureRelease(t.depth); t.depth = nullptr; }
    for (int i = 0; i < kMaxBloom; ++i) {
        if (t.bloomViews[i]) { wgpuTextureViewRelease(t.bloomViews[i]); t.bloomViews[i] = nullptr; }
        if (t.bloomTex[i]) { wgpuTextureRelease(t.bloomTex[i]); t.bloomTex[i] = nullptr; }
    }
    t.bloomCount = 0;
    t.width = t.height = 0;
}

bool createTargets(uint32_t w, uint32_t h) {
    releaseTargets();
    Targets& t = g_gpu.tg;
    t.width = w;
    t.height = h;
    const WGPUTextureUsage colorUsage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
    t.msaa = createTexture(w, h, WGPUTextureFormat_RGBA16Float, WGPUTextureUsage_RenderAttachment, 4, "msaa color");
    t.hdr = createTexture(w, h, WGPUTextureFormat_RGBA16Float, colorUsage, 1, "hdr color");
    t.depth = createTexture(w, h, WGPUTextureFormat_Depth32Float, WGPUTextureUsage_RenderAttachment, 4, "depth");
    t.msaaView = createView(t.msaa);
    t.hdrView = createView(t.hdr);
    t.depthView = createView(t.depth);
    if (!t.msaa || !t.hdr || !t.depth || !t.msaaView || !t.hdrView || !t.depthView) return false;

    uint32_t bw = std::max(1u, w / 2);
    uint32_t bh = std::max(1u, h / 2);
    for (int i = 0; i < kMaxBloom; ++i) {
        t.bloomTex[i] = createTexture(bw, bh, WGPUTextureFormat_RGBA16Float, colorUsage, 1, "bloom mip");
        t.bloomViews[i] = createView(t.bloomTex[i]);
        if (!t.bloomTex[i] || !t.bloomViews[i]) return false;
        t.bloomCount = static_cast<uint32_t>(i + 1);
        if (bw <= 4 || bh <= 4) break;
        bw = std::max(1u, bw / 2);
        bh = std::max(1u, bh / 2);
    }

    t.prefilterBG = createTextureBG(g_gpu.bloomBGL, t.hdrView, "bloom prefilter bind group");
    for (uint32_t i = 1; i < t.bloomCount; ++i) {
        t.downBG[i] = createTextureBG(g_gpu.bloomBGL, t.bloomViews[i - 1], "bloom downsample bind group");
        t.upBG[i] = createTextureBG(g_gpu.bloomBGL, t.bloomViews[i], "bloom upsample bind group");
    }
    WGPUBindGroupEntry entries[4];
    entries[0] = WGPU_BIND_GROUP_ENTRY_INIT;
    entries[0].binding = 0;
    entries[0].textureView = t.hdrView;
    entries[1] = WGPU_BIND_GROUP_ENTRY_INIT;
    entries[1].binding = 1;
    entries[1].textureView = t.bloomViews[0];
    entries[2] = WGPU_BIND_GROUP_ENTRY_INIT;
    entries[2].binding = 2;
    entries[2].sampler = g_gpu.sampler;
    entries[3] = WGPU_BIND_GROUP_ENTRY_INIT;
    entries[3].binding = 3;
    entries[3].buffer = g_gpu.postBuffer;
    entries[3].offset = 0;
    entries[3].size = sizeof(PostUbo);
    WGPUBindGroupDescriptor bd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bd.label = sv("composite bind group");
    bd.layout = g_gpu.compositeBGL;
    bd.entryCount = 4;
    bd.entries = entries;
    t.compositeBG = wgpuDeviceCreateBindGroup(g_gpu.device, &bd);
    if (!t.prefilterBG || !t.compositeBG) return false;
    for (uint32_t i = 1; i < t.bloomCount; ++i) {
        if (!t.downBG[i] || !t.upBG[i]) return false;
    }
    return true;
}

bool configureSurface(uint32_t w, uint32_t h) {
    WGPUSurfaceConfiguration cfg = WGPU_SURFACE_CONFIGURATION_INIT;
    cfg.device = g_gpu.device;
    cfg.format = g_gpu.surfaceFormat;
    cfg.usage = WGPUTextureUsage_RenderAttachment;
    cfg.width = w;
    cfg.height = h;
    cfg.alphaMode = WGPUCompositeAlphaMode_Auto;
    cfg.presentMode = WGPUPresentMode_Fifo;
    wgpuSurfaceConfigure(g_gpu.surface, &cfg);
    return true;
}

bool resizeTo(uint32_t w, uint32_t h) {
    w = std::max(1u, std::min(w, 8192u));
    h = std::max(1u, std::min(h, 8192u));
    configureSurface(w, h);
    if (!createTargets(w, h)) {
        reportError("Could not create render targets for the current window size.");
        return false;
    }
    g_gpu.width = w;
    g_gpu.height = h;
    return true;
}

void applyPendingSize() {
    int w = g_gpu.pendingW;
    int h = g_gpu.pendingH;
    if (w <= 0 || h <= 0) return;
    if (static_cast<uint32_t>(w) == g_gpu.width && static_cast<uint32_t>(h) == g_gpu.height) return;
    resizeTo(static_cast<uint32_t>(w), static_cast<uint32_t>(h));
}

// ---------------------------------------------------------------------------
// Pipelines and immutable GPU resources
// ---------------------------------------------------------------------------

WGPUShaderModule createShaderModule(const char* label, const char* code) {
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code = sv(code);
    WGPUShaderModuleDescriptor desc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    desc.nextInChain = &wgsl.chain;
    desc.label = sv(label);
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(g_gpu.device, &desc);
    if (module) {
        WGPUCompilationInfoCallbackInfo ci = WGPU_COMPILATION_INFO_CALLBACK_INFO_INIT;
        ci.mode = WGPUCallbackMode_AllowSpontaneous;
        ci.callback = onCompilationInfo;
        wgpuShaderModuleGetCompilationInfo(module, ci);
    } else {
        reportError(std::string("Shader module rejected: ") + label);
    }
    return module;
}

bool initLayouts() {
    WGPUBindGroupLayoutEntry fe = uniformEntry(0, WGPUShaderStage_Vertex | WGPUShaderStage_Fragment);
    g_gpu.frameBGL = createBGL("frame bindings", &fe, 1);
    WGPUBindGroupLayoutEntry oe = uniformEntry(0, WGPUShaderStage_Vertex | WGPUShaderStage_Fragment);
    g_gpu.objectBGL = createBGL("object bindings", &oe, 1);
    WGPUBindGroupLayoutEntry be[2] = {textureEntry(0), samplerEntry(1)};
    g_gpu.bloomBGL = createBGL("bloom bindings", be, 2);
    WGPUBindGroupLayoutEntry ce[4] = {textureEntry(0), textureEntry(1), samplerEntry(2),
                                      uniformEntry(3, WGPUShaderStage_Fragment)};
    g_gpu.compositeBGL = createBGL("composite bindings", ce, 4);
    if (!g_gpu.frameBGL || !g_gpu.objectBGL || !g_gpu.bloomBGL || !g_gpu.compositeBGL) return false;

    WGPUBindGroupLayout skyLayouts[1] = {g_gpu.frameBGL};
    WGPUPipelineLayoutDescriptor pld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    pld.label = sv("sky pipeline layout");
    pld.bindGroupLayoutCount = 1;
    pld.bindGroupLayouts = skyLayouts;
    g_gpu.skyLayout = wgpuDeviceCreatePipelineLayout(g_gpu.device, &pld);

    WGPUBindGroupLayout sceneLayouts[2] = {g_gpu.frameBGL, g_gpu.objectBGL};
    pld.label = sv("scene pipeline layout");
    pld.bindGroupLayoutCount = 2;
    pld.bindGroupLayouts = sceneLayouts;
    g_gpu.sceneLayout = wgpuDeviceCreatePipelineLayout(g_gpu.device, &pld);

    WGPUBindGroupLayout bloomLayouts[1] = {g_gpu.bloomBGL};
    pld.label = sv("bloom pipeline layout");
    pld.bindGroupLayoutCount = 1;
    pld.bindGroupLayouts = bloomLayouts;
    g_gpu.bloomLayout = wgpuDeviceCreatePipelineLayout(g_gpu.device, &pld);

    WGPUBindGroupLayout compLayouts[1] = {g_gpu.compositeBGL};
    pld.label = sv("composite pipeline layout");
    pld.bindGroupLayoutCount = 1;
    pld.bindGroupLayouts = compLayouts;
    g_gpu.compositeLayout = wgpuDeviceCreatePipelineLayout(g_gpu.device, &pld);

    return g_gpu.skyLayout && g_gpu.sceneLayout && g_gpu.bloomLayout && g_gpu.compositeLayout;
}

WGPURenderPipeline checkPipeline(WGPURenderPipeline p, const char* what) {
    if (!p) reportError(std::string("Could not create pipeline: ") + what);
    return p;
}

bool initResources() {
    World& world = *g_world;

    if (!initLayouts()) {
        reportError("Could not create WebGPU bind group layouts.");
        return false;
    }

    WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
    sd.label = sv("linear clamp sampler");
    sd.addressModeU = WGPUAddressMode_ClampToEdge;
    sd.addressModeV = WGPUAddressMode_ClampToEdge;
    sd.addressModeW = WGPUAddressMode_ClampToEdge;
    sd.magFilter = WGPUFilterMode_Linear;
    sd.minFilter = WGPUFilterMode_Linear;
    sd.mipmapFilter = WGPUMipmapFilterMode_Linear;
    sd.lodMinClamp = 0.0f;
    sd.lodMaxClamp = 32.0f;
    sd.compare = WGPUCompareFunction_Undefined;
    sd.maxAnisotropy = 1;
    g_gpu.sampler = wgpuDeviceCreateSampler(g_gpu.device, &sd);
    if (!g_gpu.sampler) {
        reportError("Could not create texture sampler.");
        return false;
    }

    // Uniform buffers + bind groups.
    g_gpu.frameBuffer = createEmptyBuffer(sizeof(FrameUbo), WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, "frame uniforms");
    g_gpu.postBuffer = createEmptyBuffer(sizeof(PostUbo), WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, "post uniforms");
    if (!g_gpu.frameBuffer || !g_gpu.postBuffer) return false;
    g_gpu.frameBG = createUniformBG(g_gpu.frameBGL, g_gpu.frameBuffer, sizeof(FrameUbo), "frame bind group");
    if (!g_gpu.frameBG) {
        reportError("Could not create frame bind group.");
        return false;
    }
    for (int i = 0; i < OBJ_COUNT; ++i) {
        char label[64];
        std::snprintf(label, sizeof(label), "object %d uniforms", i);
        g_gpu.objectBuffers[i] = createEmptyBuffer(sizeof(ObjUbo), WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, label);
        if (!g_gpu.objectBuffers[i]) return false;
        g_gpu.objectBGs[i] = createSceneBG(i);
        if (!g_gpu.objectBGs[i]) {
            reportError("Could not create object bind groups.");
            return false;
        }
    }

    // Geometry.
    g_gpu.planet = uploadMesh(world.planetMesh, "planet mesh");
    g_gpu.ring = uploadMesh(world.ringMesh, "ring mesh");
    g_gpu.ocean = uploadMesh(world.oceanMesh, "ocean mesh");
    g_gpu.boat = uploadMesh(world.boatMesh, "speedboat mesh");
    g_gpu.gate = uploadMesh(world.gateMesh, "gate mesh");
    g_gpu.crystal = uploadMesh(world.crystalMesh, "crystal mesh");
    g_gpu.quad = uploadMesh(world.quadMesh, "quad mesh");
    for (int i = 0; i < 4; ++i) {
        char label[64];
        std::snprintf(label, sizeof(label), "asteroid mesh %d", i);
        g_gpu.rocks[i] = uploadMesh(world.rockMesh[i], label);
        std::snprintf(label, sizeof(label), "rocks A instances %d", i);
        g_gpu.rockInstA[i] = uploadInstances(world.rocksA[i], label);
        std::snprintf(label, sizeof(label), "rocks B instances %d", i);
        g_gpu.rockInstB[i] = uploadInstances(world.rocksB[i], label);
    }
    g_gpu.crystalInstA = uploadInstances(world.crystalsA, "crystal A instances");
    g_gpu.crystalInstB = uploadInstances(world.crystalsB, "crystal B instances");
    g_gpu.wakeBufferA = createEmptyBuffer(static_cast<uint64_t>(kWakeMaxVerts) * sizeof(Vertex),
                                          WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst, "wake ribbon A vertices");
    g_gpu.wakeBufferB = createEmptyBuffer(static_cast<uint64_t>(kWakeMaxVerts) * sizeof(Vertex),
                                          WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst, "wake ribbon B vertices");
    g_gpu.sprayBuffer = createEmptyBuffer(static_cast<uint64_t>(kSprayMaxVerts) * sizeof(Vertex),
                                          WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst, "spray vertices");
    if (!g_gpu.planet.buffer || !g_gpu.ring.buffer || !g_gpu.ocean.buffer || !g_gpu.boat.buffer || !g_gpu.gate.buffer ||
        !g_gpu.crystal.buffer || !g_gpu.quad.buffer) {
        reportError("Could not upload procedural geometry.");
        return false;
    }
    if (!g_gpu.wakeBufferA || !g_gpu.wakeBufferB || !g_gpu.sprayBuffer) return false;

    // Shader modules.
    WGPUShaderModule skyModule = createShaderModule("sky + warp", shaders::kSkyWgsl);
    WGPUShaderModule sceneModule = createShaderModule("scene", shaders::kSceneWgsl);
    WGPUShaderModule bloomModule = createShaderModule("bloom", shaders::kBloomWgsl);
    WGPUShaderModule compositeModule = createShaderModule("composite", shaders::kCompositeWgsl);
    if (!skyModule || !sceneModule || !bloomModule || !compositeModule) return false;

    DescBuf vb;
    const WGPUVertexBufferLayout instLayouts[2] = {vb.baseLayout, vb.instLayout};
    const WGPUVertexBufferLayout baseLayouts[1] = {vb.baseLayout};
    const WGPUTextureFormat hdr = WGPUTextureFormat_RGBA16Float;
    const WGPUTextureFormat depthFmt = WGPUTextureFormat_Depth32Float;

    WGPUBlendState alphaBlend = WGPU_BLEND_STATE_INIT;
    alphaBlend.color.operation = WGPUBlendOperation_Add;
    alphaBlend.color.srcFactor = WGPUBlendFactor_SrcAlpha;
    alphaBlend.color.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
    alphaBlend.alpha.operation = WGPUBlendOperation_Add;
    alphaBlend.alpha.srcFactor = WGPUBlendFactor_One;
    alphaBlend.alpha.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
    WGPUBlendState addBlend = WGPU_BLEND_STATE_INIT;
    addBlend.color.operation = WGPUBlendOperation_Add;
    addBlend.color.srcFactor = WGPUBlendFactor_One;
    addBlend.color.dstFactor = WGPUBlendFactor_One;
    addBlend.alpha.operation = WGPUBlendOperation_Add;
    addBlend.alpha.srcFactor = WGPUBlendFactor_One;
    addBlend.alpha.dstFactor = WGPUBlendFactor_One;

    auto P = [&](const char* label, WGPUShaderModule module, const char* vs, const char* fs, WGPUPipelineLayout layout,
                 const WGPUVertexBufferLayout* buffers, size_t bufferCount, WGPUTextureFormat targetFormat,
                 WGPUTextureFormat depthFormat, bool depthWrite, WGPUCompareFunction depthCompare, uint32_t samples,
                 const WGPUBlendState* blend, WGPUCullMode cull) {
        return checkPipeline(makePipeline(label, module, vs, fs, layout, buffers, bufferCount, targetFormat,
                                          depthFormat, depthWrite, depthCompare, samples, blend, cull), label);
    };

    g_gpu.skyPipeline = P("sky", skyModule, "vs_full", "fs_sky", g_gpu.skyLayout, nullptr, 0, hdr, depthFmt,
                          false, WGPUCompareFunction_Always, 4, nullptr, WGPUCullMode_None);
    g_gpu.warpPipeline = P("warp", skyModule, "vs_full", "fs_warp", g_gpu.skyLayout, nullptr, 0, hdr, depthFmt,
                           false, WGPUCompareFunction_Always, 4, nullptr, WGPUCullMode_None);
    g_gpu.planetPipeline = P("planet", sceneModule, "vs_pnc", "fs_planet", g_gpu.sceneLayout, baseLayouts, 1, hdr,
                             depthFmt, true, WGPUCompareFunction_Less, 4, nullptr, WGPUCullMode_None);
    g_gpu.ringPipeline = P("rings", sceneModule, "vs_pnc", "fs_ring", g_gpu.sceneLayout, baseLayouts, 1, hdr,
                           depthFmt, false, WGPUCompareFunction_LessEqual, 4, &alphaBlend, WGPUCullMode_None);
    g_gpu.rockPipeline = P("asteroids", sceneModule, "vs_instanced", "fs_rock", g_gpu.sceneLayout, instLayouts, 2, hdr,
                           depthFmt, true, WGPUCompareFunction_Less, 4, nullptr, WGPUCullMode_None);
    g_gpu.crystalPipeline = P("crystals", sceneModule, "vs_instanced", "fs_crystal", g_gpu.sceneLayout, instLayouts, 2, hdr,
                              depthFmt, true, WGPUCompareFunction_Less, 4, nullptr, WGPUCullMode_None);
    g_gpu.gatePipeline = P("gate", sceneModule, "vs_pnc", "fs_gate", g_gpu.sceneLayout, baseLayouts, 1, hdr,
                           depthFmt, true, WGPUCompareFunction_Less, 4, nullptr, WGPUCullMode_None);
    g_gpu.energyPipeline = P("gate energy", sceneModule, "vs_pnc", "fs_energy", g_gpu.sceneLayout, baseLayouts, 1, hdr,
                             depthFmt, false, WGPUCompareFunction_LessEqual, 4, &addBlend, WGPUCullMode_None);
    g_gpu.oceanPipeline = P("ocean", sceneModule, "vs_ocean", "fs_ocean", g_gpu.sceneLayout, baseLayouts, 1, hdr,
                            depthFmt, true, WGPUCompareFunction_Less, 4, nullptr, WGPUCullMode_None);
    g_gpu.particlePipeline = P("particles", sceneModule, "vs_particle", "fs_particle", g_gpu.sceneLayout, nullptr, 0, hdr,
                               depthFmt, false, WGPUCompareFunction_LessEqual, 4, &addBlend, WGPUCullMode_None);
    g_gpu.boatPipeline = P("speedboat", sceneModule, "vs_pnc", "fs_boat", g_gpu.sceneLayout, baseLayouts, 1, hdr,
                           depthFmt, true, WGPUCompareFunction_Less, 4, nullptr, WGPUCullMode_None);
    g_gpu.wakePipeline = P("speedboat wake", sceneModule, "vs_pnc", "fs_wake", g_gpu.sceneLayout, baseLayouts, 1, hdr,
                           depthFmt, false, WGPUCompareFunction_LessEqual, 4, &alphaBlend, WGPUCullMode_None);
    g_gpu.sprayPipeline = P("speedboat spray", sceneModule, "vs_pnc", "fs_spray", g_gpu.sceneLayout, baseLayouts, 1, hdr,
                            depthFmt, false, WGPUCompareFunction_LessEqual, 4, &alphaBlend, WGPUCullMode_None);

    g_gpu.bloomPrefilterPipeline = P("bloom prefilter", bloomModule, "vs_full", "fs_prefilter", g_gpu.bloomLayout,
                                     nullptr, 0, hdr, WGPUTextureFormat_Undefined, false, WGPUCompareFunction_Always, 1,
                                     nullptr, WGPUCullMode_None);
    g_gpu.bloomDownPipeline = P("bloom downsample", bloomModule, "vs_full", "fs_downsample", g_gpu.bloomLayout,
                                nullptr, 0, hdr, WGPUTextureFormat_Undefined, false, WGPUCompareFunction_Always, 1,
                                nullptr, WGPUCullMode_None);
    g_gpu.bloomUpPipeline = P("bloom upsample", bloomModule, "vs_full", "fs_upsample", g_gpu.bloomLayout,
                              nullptr, 0, hdr, WGPUTextureFormat_Undefined, false, WGPUCompareFunction_Always, 1,
                              &addBlend, WGPUCullMode_None);
    g_gpu.compositePipeline = P("composite", compositeModule, "vs_full", "fs_composite", g_gpu.compositeLayout,
                                nullptr, 0, g_gpu.surfaceFormat, WGPUTextureFormat_Undefined, false,
                                WGPUCompareFunction_Always, 1, nullptr, WGPUCullMode_None);

    if (!g_gpu.skyPipeline || !g_gpu.warpPipeline || !g_gpu.planetPipeline || !g_gpu.ringPipeline ||
        !g_gpu.rockPipeline || !g_gpu.crystalPipeline || !g_gpu.gatePipeline || !g_gpu.energyPipeline ||
        !g_gpu.oceanPipeline || !g_gpu.particlePipeline || !g_gpu.boatPipeline || !g_gpu.wakePipeline ||
        !g_gpu.sprayPipeline || !g_gpu.bloomPrefilterPipeline ||
        !g_gpu.bloomDownPipeline || !g_gpu.bloomUpPipeline || !g_gpu.compositePipeline) {
        return false;
    }
    g_gpu.initialized = true;
    std::printf("[aether] GPU resources ready (surface format %d)\n", static_cast<int>(g_gpu.surfaceFormat));
    return true;
}

} // namespace
namespace {

// ---------------------------------------------------------------------------
// Per-frame uniforms and rendering
// ---------------------------------------------------------------------------

struct BoatState {
    bool valid = false;
    Vec3 pos;
    Vec3 fwd;
    Vec3 rightH;
    Vec3 vel;
    float speed = 0.0f;
    Mat4 model;
};

BoatState g_boats[2];

// Deterministic race line, expressed ahead of the camera's own flight path so
// the boats stay framed during the ocean act. Two lines weave around each other.
Vec3 boatTrackXZ(const World& w, int id, float t) {
    const float lead = (id == 0) ? 0.55f : 0.82f;
    const float tt = clampf(t + lead, 36.0f, 61.94f);
    CamSample c = w.pathB.sample(tt);
    CamSample ca = w.pathB.sample(std::min(tt + 0.25f, 61.98f));
    CamSample cb = w.pathB.sample(std::max(tt - 0.25f, 36.0f));
    Vec3 tan{ca.pos.x - cb.pos.x, 0.0f, ca.pos.z - cb.pos.z};
    tan = normalize(tan);
    Vec3 perp{-tan.z, 0.0f, tan.x};
    float s = t - 40.0f;
    float lat = (id == 0)
        ? 24.0f * std::sin(s * 0.70f + 0.4f) + 9.0f * std::sin(s * 1.32f + 2.1f) + 4.0f
        : -18.0f * std::sin(s * 0.64f + 1.5f) - 8.0f * std::sin(s * 1.22f + 0.2f) - 8.0f;
    float late = smoothstepf(58.0f, 61.0f, t);
    lat *= (1.0f - 0.55f * late);
    return Vec3{c.pos.x + perp.x * lat, 0.0f, c.pos.z + perp.z * lat};
}

BoatState computeBoatState(const World& w, int id, float t) {
    BoatState b;
    if (t < T_WARP_A_END || t >= T_NYX_END) return b;
    const float dt = 0.045f;
    Vec3 p0 = boatTrackXZ(w, id, t - dt);
    Vec3 p1 = boatTrackXZ(w, id, t + dt);
    Vec3 pc = boatTrackXZ(w, id, t);
    Vec3 vel = (p1 - p0) / (2.0f * dt);
    vel.y = 0.0f;
    float speed = length(vel);
    if (speed < 1.0f) {
        vel = Vec3{0.0f, 0.0f, -1.0f};
        speed = 1.0f;
    }
    Vec3 fwd = normalize(vel);
    Vec3 rightH = normalize(cross(Vec3{0.0f, 1.0f, 0.0f}, fwd));

    // Lateral acceleration gives the boat a natural bank into its slalom turn.
    Vec3 q0 = boatTrackXZ(w, id, t - 0.12f);
    Vec3 q1 = boatTrackXZ(w, id, t + 0.12f);
    Vec3 accel = (q1 - pc * 2.0f + q0) / (0.12f * 0.12f);
    float latAccel = dot(accel, rightH);
    float roll = clampf(-latAccel * 0.009f, -0.34f, 0.34f);

    // Probe the same wave field the GPU renders, over the hull footprint.
    const float Lf = 5.4f * kBoatScale, Wd = 1.25f * kBoatScale;
    float hC = oceanSurfaceHeightCpu(pc.x, pc.z, t);
    float hBow = oceanSurfaceHeightCpu(pc.x + fwd.x * Lf, pc.z + fwd.z * Lf, t);
    float hStern = oceanSurfaceHeightCpu(pc.x - fwd.x * Lf, pc.z - fwd.z * Lf, t);
    float hRight = oceanSurfaceHeightCpu(pc.x + rightH.x * Wd, pc.z + rightH.z * Wd, t);
    float hLeft = oceanSurfaceHeightCpu(pc.x - rightH.x * Wd, pc.z - rightH.z * Wd, t);
    float slopeF = (hBow - hStern) / (2.0f * Lf);
    float slopeR = (hRight - hLeft) / (2.0f * Wd);
    Vec3 up = normalize(Vec3{-(slopeF * fwd.x + slopeR * rightH.x), 1.0f,
                              -(slopeF * fwd.z + slopeR * rightH.z)});
    Vec3 fwdPlane = normalize(fwd - up * dot(fwd, up));
    Vec3 xAxis = normalize(cross(up, fwdPlane));

    // Launch off rising crests: the faster the sea lifts the hull, the more air it gets.
    Vec3 pp = boatTrackXZ(w, id, t - 0.08f);
    float hPrev = oceanSurfaceHeightCpu(pp.x, pp.z, t - 0.08f);
    float vUp = (hC - hPrev) / 0.08f;
    float lift = 0.30f + clampf(vUp * 0.10f, 0.0f, 1.90f)
               + clampf((speed - 45.0f) * 0.0035f, 0.0f, 0.45f);
    Vec3 pos{pc.x, hC + lift, pc.z};

    b.valid = true;
    b.pos = pos;
    b.fwd = fwdPlane;
    b.rightH = rightH;
    b.vel = vel;
    b.speed = speed;
    b.model = translate(pos) * basisFromAxes(xAxis, up, fwdPlane) * scaleM(kBoatScale) * rotateZ(roll);
    return b;
}

void buildWake(const World& w, int id, float t, std::vector<Vertex>& out) {
    out.clear();
    const float maxAge = 2.15f;
    const float step = maxAge / static_cast<float>(kWakeSamples - 1);
    bool havePrev = false;
    Vertex prevL{}, prevR{};
    for (int k = 0; k < kWakeSamples; ++k) {
        float age = static_cast<float>(k) * step;
        float ts = t - age;
        if (ts < T_WARP_A_END + 0.02f) break;
        BoatState b = computeBoatState(w, id, ts);
        if (!b.valid) break;
        float frac = age / maxAge;
        float halfW = 1.25f * kBoatScale + 7.2f * std::sqrt(frac);
        Vec3 right = b.rightH;
        Vec3 pl{b.pos.x - right.x * halfW, 0.0f, b.pos.z - right.z * halfW};
        Vec3 pr{b.pos.x + right.x * halfW, 0.0f, b.pos.z + right.z * halfW};
        pl.y = oceanSurfaceHeightCpu(pl.x, pl.z, t) + 0.52f;
        pr.y = oceanSurfaceHeightCpu(pr.x, pr.z, t) + 0.52f;
        Vertex vl = mkVert(pl, Vec3{0.0f, 1.0f, 0.0f}, Vec2{0.0f, frac}, Vec4{1, 1, 1, 1});
        Vertex vr = mkVert(pr, Vec3{0.0f, 1.0f, 0.0f}, Vec2{1.0f, frac}, Vec4{1, 1, 1, 1});
        if (havePrev) {
            out.push_back(prevL); out.push_back(vl); out.push_back(vr);
            out.push_back(prevL); out.push_back(vr); out.push_back(prevR);
        }
        prevL = vl; prevR = vr;
        havePrev = true;
    }
}

void pushSprayQuad(std::vector<Vertex>& out, const Vec3& center, float size, const Vec4& color, const CameraFrame& cam) {
    Vec3 r = cam.right * size;
    Vec3 u = cam.up * size;
    Vec3 p0 = center - r - u, p1 = center + r - u, p2 = center + r + u, p3 = center - r + u;
    Vec3 n{0.0f, 1.0f, 0.0f};
    out.push_back(mkVert(p0, n, {0, 0}, color));
    out.push_back(mkVert(p1, n, {1, 0}, color));
    out.push_back(mkVert(p2, n, {1, 1}, color));
    out.push_back(mkVert(p0, n, {0, 0}, color));
    out.push_back(mkVert(p2, n, {1, 1}, color));
    out.push_back(mkVert(p3, n, {0, 1}, color));
}

void buildSpray(const World& w, int id, float t, const CameraFrame& cam, std::vector<Vertex>& out) {
    if (t < T_WARP_A_END + 0.02f) return;
    const int bowCount = 60;
    for (int j = 0; j < kSprayPerBoat; ++j) {
        bool bow = (j < bowCount);
        float r0 = hashF(static_cast<uint32_t>(id * 7919 + j * 104729 + 17));
        float r1 = hashF(static_cast<uint32_t>(id * 1543 + j * 92821 + 3));
        float r2 = hashF(static_cast<uint32_t>(id * 3571 + j * 68917 + 29));
        float r3 = hashF(static_cast<uint32_t>(id * 127 + (j + 131) * 7919 + 11));
        float life = bow ? (0.42f + 0.24f * r0) : (0.50f + 0.22f * r0);
        float age = fractf(t / life + r1) * life;
        float spawnT = t - age;
        if (spawnT < T_WARP_A_END + 0.02f) continue;
        BoatState sp = computeBoatState(w, id, spawnT);
        if (!sp.valid) continue;
        float u = age / life;
        Vec3 origin, v0;
        float baseSize, baseAlpha;
        Vec4 baseCol;
        if (bow) {
            float side = (j % 2 == 0) ? 1.0f : -1.0f;
            origin = sp.pos + sp.fwd * ((5.6f + 0.4f * r2) * kBoatScale)
                   + sp.rightH * (side * (0.18f + 0.50f * r1) * kBoatScale)
                   + Vec3{0.0f, 0.12f * kBoatScale, 0.0f};
            v0 = sp.vel * (0.20f + 0.14f * r2) + sp.rightH * (side * (3.2f + 6.0f * r1))
               + Vec3{0.0f, 4.6f + 6.5f * r3, 0.0f} + sp.fwd * (1.0f + 2.5f * r2);
            baseSize = (0.24f + 0.40f * r1) * kBoatScale;
            baseAlpha = 0.50f + 0.25f * r0;
            baseCol = Vec4{0.82f, 0.92f, 1.0f, 1.0f};
        } else {
            origin = sp.pos - sp.fwd * ((6.2f + 0.5f * r2) * kBoatScale)
                   + sp.rightH * ((r1 - 0.5f) * 0.9f * kBoatScale)
                   + Vec3{0.0f, 0.25f * kBoatScale, 0.0f};
            v0 = sp.vel * 0.16f + Vec3{0.0f, 7.5f + 7.5f * r3, 0.0f}
               + sp.rightH * ((r2 - 0.5f) * 4.5f) - sp.fwd * (0.6f + 1.6f * r1);
            baseSize = (0.45f + 0.60f * r1) * kBoatScale;
            baseAlpha = 0.42f + 0.25f * r0;
            baseCol = Vec4{0.86f, 0.93f, 1.0f, 1.0f};
        }
        float g = -15.5f;
        Vec3 center = origin + v0 * age + Vec3{0.0f, 0.5f * g * age * age, 0.0f};
        float size = baseSize * (0.55f + 1.9f * u);
        float alpha = baseAlpha * std::pow(1.0f - u, 1.25f) * smoothstepf(0.0f, 0.06f, u + 0.02f);
        baseCol.w = clampf(alpha, 0.0f, 0.85f);
        if (baseCol.w > 0.01f) pushSprayQuad(out, center, size, baseCol, cam);
    }
}

void uploadBoatFx(float t, const CameraFrame& cam, bool active) {
    static std::vector<Vertex> wakeA, wakeB, spray;
    g_gpu.wakeVertsA = g_gpu.wakeVertsB = g_gpu.sprayVerts = 0;
    if (!active) return;
    wakeA.reserve(kWakeMaxVerts);
    wakeB.reserve(kWakeMaxVerts);
    spray.reserve(kSprayMaxVerts);
    buildWake(*g_world, 0, t, wakeA);
    buildWake(*g_world, 1, t, wakeB);
    spray.clear();
    buildSpray(*g_world, 0, t, cam, spray);
    buildSpray(*g_world, 1, t, cam, spray);
    if (!wakeA.empty()) {
        wgpuQueueWriteBuffer(g_gpu.queue, g_gpu.wakeBufferA, 0, wakeA.data(), wakeA.size() * sizeof(Vertex));
        g_gpu.wakeVertsA = static_cast<uint32_t>(wakeA.size());
    }
    if (!wakeB.empty()) {
        wgpuQueueWriteBuffer(g_gpu.queue, g_gpu.wakeBufferB, 0, wakeB.data(), wakeB.size() * sizeof(Vertex));
        g_gpu.wakeVertsB = static_cast<uint32_t>(wakeB.size());
    }
    if (!spray.empty()) {
        wgpuQueueWriteBuffer(g_gpu.queue, g_gpu.sprayBuffer, 0, spray.data(), spray.size() * sizeof(Vertex));
        g_gpu.sprayVerts = static_cast<uint32_t>(spray.size());
    }
}

ObjUbo makeObj(const Mat4& model, const Vec4& a = Vec4{}, const Vec4& b = Vec4{}, const Vec4& p = Vec4{},
               const Vec4& p2 = Vec4{}) {
    ObjUbo o{};
    std::memcpy(o.model, model.m, sizeof(o.model));
    o.colorA = a; o.colorB = b; o.params = p; o.params2 = p2;
    return o;
}

void fillObjectUbos(float t, bool inWarp, bool isB) {
    World& w = *g_world;
    ObjUbo o[OBJ_COUNT] = {};
    const Mat4 I = Mat4::identity();

    if (!inWarp) {
        if (!isB) {
            const Mat4 planetModel = translate(A_PLANET_CENTER) * scaleM(A_PLANET_RADIUS);
            o[OBJ_PLANET_A] = makeObj(planetModel,
                Vec4{1.7f, 1.0f, 1.0f, 0.0f}, Vec4{1.0f, 1.0f, 1.0f, 1.0f},
                Vec4{0.5f * A_RING_OUTER, A_RING_OUTER, 0.82f, 0.86f});

            const Mat4 ringModel = translate(A_PLANET_CENTER) * scaleM(A_RING_OUTER);
            o[OBJ_RING_A] = makeObj(ringModel,
                Vec4{1.7f, 0.86f, 1.0f, 0.55f}, Vec4{0.88f, 0.90f, 0.94f, 0.92f},
                Vec4{A_PLANET_RADIUS, 0.95f, 0.0f, 0.0f});

            for (int i = 0; i < 4; ++i) {
                o[OBJ_ROCKS_A0 + i] = makeObj(I, Vec4{1.0f, 1.0f, 1.0f, 1.0f});
            }
            o[OBJ_CRYSTALS_A] = makeObj(I, Vec4{1, 1, 1, 1}, Vec4{1, 1, 1, 1}, Vec4{0.90f, 0.0f, 0.0f, 0.0f});

            const Mat4 gateFrame = frameFromNormal(w.gateANormal);
            const Mat4 gateModel = translate(w.gateACenter) * gateFrame * rotateZ(t * 0.18f) * scaleM(w.gateAScale);
            o[OBJ_GATE_A] = makeObj(gateModel,
                Vec4{0.06f, 0.55f, 1.0f, 1.0f}, Vec4{1.0f, 0.22f, 0.58f, 1.0f},
                Vec4{0.0f, 0.85f, 0.0f, 2.3f});

            float fadeA = 1.0f - 0.92f * smoothstepf(T_GATE_END - 2.2f, T_GATE_END - 0.25f, t);
            const Mat4 energyModel = translate(w.gateACenter) * gateFrame * rotateZ(-t * 0.46f) * scaleM(w.energyAScale);
            o[OBJ_ENERGY_A] = makeObj(energyModel,
                Vec4{0.16f, 0.55f, 1.0f, 1.0f}, Vec4{0.50f, 0.18f, 1.0f, 1.0f},
                Vec4{fadeA, 0.95f, 0.0f, 4.1f});

            o[OBJ_PARTICLES_A] = makeObj(I,
                Vec4{0.62f, 0.82f, 1.0f, 0.92f}, Vec4{0.72f, 0.50f, 1.0f, 3.7f},
                Vec4{static_cast<float>(kParticleCountA), 285.0f, 1.05f, 1.0f});
        } else {
            const Mat4 moonModel = translate(MOON_B_CENTER) * scaleM(MOON_B_RADIUS);
            o[OBJ_PLANET_B] = makeObj(moonModel,
                Vec4{3.1f, 0.62f, 0.85f, 1.0f}, Vec4{0.88f, 0.95f, 1.08f, 0.96f},
                Vec4{0.0f, 0.0f, 0.0f, 0.86f});

            const Mat4 moonRingModel = translate(MOON_B_CENTER) * rotateZ(0.36f) * rotateX(0.24f) * scaleM(RING_B_OUTER);
            o[OBJ_RING_B] = makeObj(moonRingModel,
                Vec4{4.4f, 0.56f, 1.0f, 0.62f}, Vec4{0.80f, 0.88f, 1.08f, 0.95f},
                Vec4{MOON_B_RADIUS, 0.0f, 0.0f, 0.0f});

            const Mat4 oceanModel = translate(B_BASE);
            o[OBJ_OCEAN_B] = makeObj(oceanModel,
                Vec4{0.22f, 0.68f, 0.85f, 1.0f}, Vec4{0.0f, 0.0f, 0.0f, 1.0f},
                Vec4{PORTAL_B_LOCAL.x, PORTAL_B_LOCAL.z, 0.0f, 1.0f});

            for (int i = 0; i < 4; ++i) {
                o[OBJ_ROCKS_B0 + i] = makeObj(I, Vec4{1.0f, 1.0f, 1.0f, 1.0f});
            }
            o[OBJ_CRYSTALS_B] = makeObj(I, Vec4{1, 1, 1, 1}, Vec4{1, 1, 1, 1}, Vec4{0.86f, 0.0f, 0.0f, 0.0f});

            const Mat4 portalFrame = frameFromNormal(w.portalNormal);
            const Mat4 portalModel = translate(w.portalCenter) * portalFrame * rotateZ(-t * 0.10f) * scaleM(w.gateBScale);
            o[OBJ_GATE_B] = makeObj(portalModel,
                Vec4{1.0f, 0.50f, 0.14f, 1.0f}, Vec4{0.10f, 0.68f, 0.85f, 1.0f},
                Vec4{0.0f, 0.75f, 0.0f, 5.3f});

            float fadeB = 1.0f - 0.92f * smoothstepf(T_NYX_END - 2.4f, T_NYX_END - 0.25f, t);
            const Mat4 portalEnergy = translate(w.portalCenter) * portalFrame * rotateZ(t * 0.36f) * scaleM(w.energyBScale);
            o[OBJ_ENERGY_B] = makeObj(portalEnergy,
                Vec4{1.0f, 0.55f, 0.18f, 1.0f}, Vec4{0.13f, 0.65f, 0.90f, 1.0f},
                Vec4{fadeB, 0.82f, 0.0f, 7.2f});

            o[OBJ_PARTICLES_B] = makeObj(I,
                Vec4{1.0f, 0.68f, 0.32f, 1.10f}, Vec4{0.30f, 1.0f, 0.86f, 9.4f},
                Vec4{static_cast<float>(kParticleCountB), 270.0f, 1.12f, 1.0f});

            if (g_boats[0].valid) {
                o[OBJ_BOAT_A] = makeObj(g_boats[0].model,
                    Vec4{0.93f, 0.91f, 0.84f, 1.0f}, Vec4{1.0f, 0.26f, 0.035f, 1.0f},
                    Vec4{0.0f, 0.0f, 0.0f, 0.0f});
            }
            if (g_boats[1].valid) {
                o[OBJ_BOAT_B] = makeObj(g_boats[1].model,
                    Vec4{0.045f, 0.080f, 0.150f, 1.0f}, Vec4{0.02f, 0.78f, 0.95f, 1.0f},
                    Vec4{0.0f, 0.0f, 0.0f, 0.0f});
            }
            o[OBJ_WAKE] = makeObj(I, Vec4{1, 1, 1, 1}, Vec4{1, 1, 1, 1}, Vec4{0, 0, 0, 0});
            o[OBJ_SPRAY] = makeObj(I, Vec4{1, 1, 1, 1}, Vec4{1, 1, 1, 1}, Vec4{0, 0, 0, 0});
        }
    }

    for (int i = 0; i < OBJ_COUNT; ++i) {
        wgpuQueueWriteBuffer(g_gpu.queue, g_gpu.objectBuffers[i], 0, &o[i], sizeof(ObjUbo));
    }
}

void renderFrame() {
    World& w = *g_world;
    const float t = g_time;
    const float aspect = static_cast<float>(g_gpu.width) / static_cast<float>(std::max(1u, g_gpu.height));
    const bool inWarpA = (t >= T_GATE_END && t < T_WARP_A_END);
    const bool inWarpB = (t >= T_NYX_END);
    const bool inWarp = inWarpA || inWarpB;
    const bool isB = (t >= T_WARP_A_END && t < T_NYX_END);
    const float flash = g_flash * g_flash * (3.0f - 2.0f * g_flash);

    FrameUbo fu{};
    PostUbo pu{};
    Vec3 sunDir{0.0f, 0.0f, -1.0f};
    pu.params = Vec4{1.02f, 0.58f, 1.06f, 0.44f};
    pu.screen = Vec4{static_cast<float>(g_gpu.width), static_cast<float>(g_gpu.height), t, 0.022f};
    pu.sun = Vec4{0.0f, 0.0f, 0.0f, aspect};
    pu.flash = Vec4{flash, 0.0f, inWarp ? 0.0045f : 0.0018f, 0.0f};
    CameraFrame cam{};
    g_boats[0] = BoatState{};
    g_boats[1] = BoatState{};

    if (inWarp) {
        const float phase = inWarpA ? (t - T_GATE_END) / (T_WARP_A_END - T_GATE_END)
                                    : (t - T_NYX_END) / (T_WARP_B_END - T_NYX_END);
        const float elapsed = inWarpA ? t - T_GATE_END : t - T_NYX_END;
        fu.camPosTime = Vec4{0.0f, 0.0f, 0.0f, t};
        fu.camRightTan = Vec4{1.0f, 0.0f, 0.0f, 0.6f};
        fu.camUpAspect = Vec4{0.0f, 1.0f, 0.0f, aspect};
        fu.camFwd = Vec4{0.0f, 0.0f, -1.0f, 0.0f};
        fu.flashFade = Vec4{flash, 0.0f, 0.0f, inWarpB ? 1.0f : 0.0f};
        fu.warp = Vec4{clampf(phase, 0.0f, 1.0f), 1.0f, elapsed, 0.0f};
        pu.params = Vec4{inWarpB ? 0.82f : 1.0f, 0.62f, 1.08f, 0.46f};
    } else {
        const CamSample cs = isB ? w.pathB.sample(t) : w.pathA.sample(t);
        const float tinyYaw = 0.0030f * std::sin(t * 0.37f) + 0.0018f * std::sin(t * 0.83f + 1.0f);
        const float tinyPitch = 0.0024f * std::sin(t * 0.41f + 2.0f);
        cam = makeCameraFrame(cs.pos, cs.target, radians(cs.fovDeg), aspect, radians(cs.rollDeg),
                              g_lookYaw + tinyYaw, g_lookPitch + tinyPitch);
        sunDir = isB ? B_SUN_DIR : A_SUN_DIR;
        std::memcpy(fu.viewProj, cam.viewProj.m, sizeof(fu.viewProj));
        fu.camPosTime = Vec4{cam.pos, t};
        fu.camRightTan = Vec4{cam.right, std::tan(cam.fovY * 0.5f)};
        fu.camUpAspect = Vec4{cam.up, aspect};
        fu.camFwd = Vec4{cam.forward, 0.0f};
        fu.sunDirInt = Vec4{sunDir, isB ? 0.94f : 1.28f};
        fu.sunColorMode = isB ? Vec4{1.0f, 0.52f, 0.26f, 1.0f} : Vec4{1.0f, 0.86f, 0.72f, 0.0f};
        fu.ambient = isB ? Vec4{0.036f, 0.044f, 0.085f, 0.0f} : Vec4{0.020f, 0.030f, 0.065f, 0.0f};
        fu.flashFade = Vec4{flash, 0.0f, 0.0f, 0.0f};
        pu.params = isB ? Vec4{0.96f, 0.55f, 1.08f, 0.46f} : Vec4{1.02f, 0.58f, 1.06f, 0.44f};

        // Locate the sun on screen for the anamorphic flare.
        Vec4 clip = cam.viewProj * Vec4{sunDir, 0.0f};
        if (clip.w > 1e-4f) {
            float nx = clip.x / clip.w;
            float ny = clip.y / clip.w;
            float m = std::max(std::fabs(nx), std::fabs(ny));
            float vis = 1.0f - smoothstepf(0.76f, 1.06f, m);
            pu.sun = Vec4{nx * 0.5f + 0.5f, 0.5f - ny * 0.5f, vis, aspect};
        }
    }

    if (isB && !inWarp) {
        g_boats[0] = computeBoatState(w, 0, t);
        g_boats[1] = computeBoatState(w, 1, t);
    }
    fillObjectUbos(t, inWarp, isB);
    uploadBoatFx(t, cam, isB && !inWarp);
    wgpuQueueWriteBuffer(g_gpu.queue, g_gpu.frameBuffer, 0, &fu, sizeof(fu));
    wgpuQueueWriteBuffer(g_gpu.queue, g_gpu.postBuffer, 0, &pu, sizeof(pu));

    WGPUSurfaceTexture st = WGPU_SURFACE_TEXTURE_INIT;
    wgpuSurfaceGetCurrentTexture(g_gpu.surface, &st);
    if (st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
        st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
        if (st.status == WGPUSurfaceGetCurrentTextureStatus_Outdated) {
            configureSurface(g_gpu.width, g_gpu.height);
        } else if (st.status == WGPUSurfaceGetCurrentTextureStatus_Lost) {
            resizeTo(g_gpu.width, g_gpu.height);
        }
        return;
    }
    WGPUTextureView surfView = createView(st.texture);
    if (!surfView) {
        wgpuTextureRelease(st.texture);
        return;
    }

    WGPUCommandEncoderDescriptor ed = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
    ed.label = sv("aether frame encoder");
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(g_gpu.device, &ed);
    if (!enc) {
        wgpuTextureViewRelease(surfView);
        wgpuTextureRelease(st.texture);
        return;
    }

    Targets& tg = g_gpu.tg;
    // --- Scene pass -------------------------------------------------------
    {
        WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca.view = tg.msaaView;
        ca.resolveTarget = tg.hdrView;
        ca.loadOp = WGPULoadOp_Clear;
        ca.storeOp = WGPUStoreOp_Discard;
        ca.clearValue = WGPUColor{0.0, 0.0, 0.0, 1.0};
        WGPURenderPassDepthStencilAttachment da = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
        da.view = tg.depthView;
        da.depthLoadOp = WGPULoadOp_Clear;
        da.depthStoreOp = WGPUStoreOp_Discard;
        da.depthClearValue = 1.0f;
        WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rp.label = sv("scene pass");
        rp.colorAttachmentCount = 1;
        rp.colorAttachments = &ca;
        rp.depthStencilAttachment = &da;
        WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
        if (pass) {
            wgpuRenderPassEncoderSetBindGroup(pass, 0, g_gpu.frameBG, 0, nullptr);

            auto drawMesh = [&](WGPURenderPipeline pipe, const MeshBuf& mesh, int obj) {
                if (!pipe || !mesh.buffer) return;
                wgpuRenderPassEncoderSetPipeline(pass, pipe);
                wgpuRenderPassEncoderSetBindGroup(pass, 1, g_gpu.objectBGs[obj], 0, nullptr);
                wgpuRenderPassEncoderSetVertexBuffer(pass, 0, mesh.buffer, 0, WGPU_WHOLE_SIZE);
                wgpuRenderPassEncoderDraw(pass, mesh.verts, 1, 0, 0);
            };
            auto drawInstanced = [&](WGPURenderPipeline pipe, const MeshBuf& mesh, const InstBuf& inst, int obj) {
                if (!pipe || !mesh.buffer || !inst.buffer || inst.count == 0) return;
                wgpuRenderPassEncoderSetPipeline(pass, pipe);
                wgpuRenderPassEncoderSetBindGroup(pass, 1, g_gpu.objectBGs[obj], 0, nullptr);
                wgpuRenderPassEncoderSetVertexBuffer(pass, 0, mesh.buffer, 0, WGPU_WHOLE_SIZE);
                wgpuRenderPassEncoderSetVertexBuffer(pass, 1, inst.buffer, 0, WGPU_WHOLE_SIZE);
                wgpuRenderPassEncoderDraw(pass, mesh.verts, inst.count, 0, 0);
            };
            auto drawParticles = [&](int obj, uint32_t count) {
                if (!g_gpu.particlePipeline) return;
                wgpuRenderPassEncoderSetPipeline(pass, g_gpu.particlePipeline);
                wgpuRenderPassEncoderSetBindGroup(pass, 1, g_gpu.objectBGs[obj], 0, nullptr);
                wgpuRenderPassEncoderDraw(pass, 6, count, 0, 0);
            };
            auto drawDynamic = [&](WGPURenderPipeline pipe, WGPUBuffer buffer, uint32_t verts, int obj) {
                if (!pipe || !buffer || verts == 0) return;
                wgpuRenderPassEncoderSetPipeline(pass, pipe);
                wgpuRenderPassEncoderSetBindGroup(pass, 1, g_gpu.objectBGs[obj], 0, nullptr);
                wgpuRenderPassEncoderSetVertexBuffer(pass, 0, buffer, 0, WGPU_WHOLE_SIZE);
                wgpuRenderPassEncoderDraw(pass, verts, 1, 0, 0);
            };

            if (inWarp) {
                wgpuRenderPassEncoderSetPipeline(pass, g_gpu.warpPipeline);
                wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
            } else {
                wgpuRenderPassEncoderSetPipeline(pass, g_gpu.skyPipeline);
                wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
                if (!isB) {
                    drawMesh(g_gpu.planetPipeline, g_gpu.planet, OBJ_PLANET_A);
                    for (int i = 0; i < 4; ++i) {
                        drawInstanced(g_gpu.rockPipeline, g_gpu.rocks[i], g_gpu.rockInstA[i], OBJ_ROCKS_A0 + i);
                    }
                    drawInstanced(g_gpu.crystalPipeline, g_gpu.crystal, g_gpu.crystalInstA, OBJ_CRYSTALS_A);
                    drawMesh(g_gpu.gatePipeline, g_gpu.gate, OBJ_GATE_A);
                    // Transparent / emissive overlays.
                    drawMesh(g_gpu.ringPipeline, g_gpu.ring, OBJ_RING_A);
                    drawMesh(g_gpu.energyPipeline, g_gpu.quad, OBJ_ENERGY_A);
                    drawParticles(OBJ_PARTICLES_A, static_cast<uint32_t>(kParticleCountA));
                } else {
                    drawMesh(g_gpu.planetPipeline, g_gpu.planet, OBJ_PLANET_B);
                    drawMesh(g_gpu.oceanPipeline, g_gpu.ocean, OBJ_OCEAN_B);
                    for (int i = 0; i < 4; ++i) {
                        drawInstanced(g_gpu.rockPipeline, g_gpu.rocks[i], g_gpu.rockInstB[i], OBJ_ROCKS_B0 + i);
                    }
                    drawInstanced(g_gpu.crystalPipeline, g_gpu.crystal, g_gpu.crystalInstB, OBJ_CRYSTALS_B);
                    drawMesh(g_gpu.gatePipeline, g_gpu.gate, OBJ_GATE_B);
                    if (g_boats[0].valid) drawMesh(g_gpu.boatPipeline, g_gpu.boat, OBJ_BOAT_A);
                    if (g_boats[1].valid) drawMesh(g_gpu.boatPipeline, g_gpu.boat, OBJ_BOAT_B);
                    drawMesh(g_gpu.ringPipeline, g_gpu.ring, OBJ_RING_B);
                    drawMesh(g_gpu.energyPipeline, g_gpu.quad, OBJ_ENERGY_B);
                    drawDynamic(g_gpu.wakePipeline, g_gpu.wakeBufferA, g_gpu.wakeVertsA, OBJ_WAKE);
                    drawDynamic(g_gpu.wakePipeline, g_gpu.wakeBufferB, g_gpu.wakeVertsB, OBJ_WAKE);
                    drawDynamic(g_gpu.sprayPipeline, g_gpu.sprayBuffer, g_gpu.sprayVerts, OBJ_SPRAY);
                    drawParticles(OBJ_PARTICLES_B, static_cast<uint32_t>(kParticleCountB));
                }
            }
            wgpuRenderPassEncoderEnd(pass);
            wgpuRenderPassEncoderRelease(pass);
        }
    }

    // --- Bloom chain ------------------------------------------------------
    auto bloomPass = [&](WGPURenderPipeline pipe, WGPUBindGroup bg, WGPUTextureView target, bool load,
                         WGPULoadOp loadOp, const char* label) {
        if (!pipe || !bg || !target) return;
        WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca.view = target;
        ca.resolveTarget = nullptr;
        ca.loadOp = loadOp;
        ca.storeOp = WGPUStoreOp_Store;
        ca.clearValue = WGPUColor{0.0, 0.0, 0.0, 0.0};
        WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rp.label = sv(label);
        rp.colorAttachmentCount = 1;
        rp.colorAttachments = &ca;
        rp.depthStencilAttachment = nullptr;
        WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(enc, &rp);
        if (!p) return;
        wgpuRenderPassEncoderSetPipeline(p, pipe);
        wgpuRenderPassEncoderSetBindGroup(p, 0, bg, 0, nullptr);
        wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0);
        wgpuRenderPassEncoderEnd(p);
        wgpuRenderPassEncoderRelease(p);
        (void)load;
    };

    if (tg.bloomCount > 0) {
        bloomPass(g_gpu.bloomPrefilterPipeline, tg.prefilterBG, tg.bloomViews[0], false, WGPULoadOp_Clear, "bloom prefilter");
        for (uint32_t i = 1; i < tg.bloomCount; ++i) {
            bloomPass(g_gpu.bloomDownPipeline, tg.downBG[i], tg.bloomViews[i], false, WGPULoadOp_Clear, "bloom downsample");
        }
        for (int i = static_cast<int>(tg.bloomCount) - 1; i >= 1; --i) {
            bloomPass(g_gpu.bloomUpPipeline, tg.upBG[i], tg.bloomViews[i - 1], true, WGPULoadOp_Load, "bloom upsample");
        }
    }

    // --- Composite pass ---------------------------------------------------
    {
        WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        ca.view = surfView;
        ca.resolveTarget = nullptr;
        ca.loadOp = WGPULoadOp_Clear;
        ca.storeOp = WGPUStoreOp_Store;
        ca.clearValue = WGPUColor{0.0, 0.0, 0.0, 1.0};
        WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rp.label = sv("composite pass");
        rp.colorAttachmentCount = 1;
        rp.colorAttachments = &ca;
        rp.depthStencilAttachment = nullptr;
        WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(enc, &rp);
        if (p) {
            wgpuRenderPassEncoderSetPipeline(p, g_gpu.compositePipeline);
            wgpuRenderPassEncoderSetBindGroup(p, 0, tg.compositeBG, 0, nullptr);
            wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0);
            wgpuRenderPassEncoderEnd(p);
            wgpuRenderPassEncoderRelease(p);
        }
    }

    WGPUCommandBufferDescriptor cbd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
    cbd.label = sv("aether frame commands");
    WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, &cbd);
    wgpuCommandEncoderRelease(enc);
    if (cmd) {
        wgpuQueueSubmit(g_gpu.queue, 1, &cmd);
        wgpuCommandBufferRelease(cmd);
    }
    wgpuTextureViewRelease(surfView);
    wgpuTextureRelease(st.texture);
}

// ---------------------------------------------------------------------------
// Main loop + timeline
// ---------------------------------------------------------------------------

void mainFrame(void*) {
    const double now = emscripten_get_now();
    float realDt = static_cast<float>((now - g_lastMs) * 0.001);
    g_lastMs = now;
    if (realDt < 0.0f) realDt = 0.0f;
    if (realDt > 0.1f) realDt = 0.1f;
    if (realDt > 0.0005f) {
        float inst = 1.0f / realDt;
        g_fps = (g_fps <= 0.0f) ? inst : lerpf(g_fps, inst, 0.06f);
    }
    if (!g_gpu.deviceReady || !g_gpu.initialized) return;
    applyPendingSize();
    if (!g_gpu.tg.msaaView) return;

    const float simDt = std::min(realDt, 0.05f);
    bool trigger = false;
    if (!g_paused && simDt > 0.0f) {
        const float prev = g_time;
        float raw = prev + simDt * g_speed;
        const bool wrapped = raw >= T_LOOP;
        if (wrapped) {
            raw = std::fmod(raw, T_LOOP);
            trigger = true;
        } else {
            const float marks[3] = {T_GATE_END, T_WARP_A_END, T_NYX_END};
            for (int i = 0; i < 3; ++i) {
                if (prev < marks[i] && raw >= marks[i]) trigger = true;
            }
        }
        g_time = raw;
    }
    if (trigger) g_flash = 1.0f;
    else g_flash = std::max(0.0f, g_flash - realDt / 0.9f);

    // Smooth free-look; springs back to the rail when the pointer is released.
    if (!g_lookHeld) {
        const float damp = 1.0f - std::exp(-realDt * 2.6f);
        g_lookTargetYaw = lerpf(g_lookTargetYaw, 0.0f, damp);
        g_lookTargetPitch = lerpf(g_lookTargetPitch, 0.0f, damp);
    }
    const float follow = 1.0f - std::exp(-realDt * 16.0f);
    g_lookYaw += (g_lookTargetYaw - g_lookYaw) * follow;
    g_lookPitch += (g_lookTargetPitch - g_lookPitch) * follow;

    renderFrame();
}

// ---------------------------------------------------------------------------
// Request adapter / device
// ---------------------------------------------------------------------------

void onDevice(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void*, void*) {
    if (status != WGPURequestDeviceStatus_Success || !device) {
        reportError("Could not create a WebGPU device: " + toStr(message));
        return;
    }
    g_gpu.device = device;
    g_gpu.queue = wgpuDeviceGetQueue(device);
    if (!g_gpu.queue) {
        reportError("Could not obtain the WebGPU queue.");
        return;
    }
    g_gpu.deviceReady = true;
    if (!initResources()) {
        reportError("WebGPU initialization failed. Check the browser console for details.");
        return;
    }
    g_lastMs = emscripten_get_now();
    reportReady();
    emscripten_set_main_loop_arg(mainFrame, nullptr, 0, 0);
}

void onAdapter(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void*, void*) {
    if (status != WGPURequestAdapterStatus_Success || !adapter) {
        reportError("WebGPU is not available on this browser or GPU: " + toStr(message));
        return;
    }
    g_gpu.adapter = adapter;
    g_gpu.surfaceFormat = pickSurfaceFormat(adapter);

    WGPUDeviceDescriptor desc = WGPU_DEVICE_DESCRIPTOR_INIT;
    desc.label = sv("Aether Drift device");
    desc.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
    desc.deviceLostCallbackInfo.callback = onDeviceLost;
    desc.uncapturedErrorCallbackInfo.callback = onUncapturedError;

    WGPURequestDeviceCallbackInfo ci = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
    ci.mode = WGPUCallbackMode_AllowSpontaneous;
    ci.callback = onDevice;
    wgpuAdapterRequestDevice(adapter, &desc, ci);
}

} // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE float aether_get_time() { return g_time; }
EMSCRIPTEN_KEEPALIVE float aether_get_fps() { return g_fps; }
EMSCRIPTEN_KEEPALIVE float aether_get_speed() { return g_speed; }
EMSCRIPTEN_KEEPALIVE float aether_get_loop_length() { return T_LOOP; }
EMSCRIPTEN_KEEPALIVE int aether_get_act() { return computeAct(g_time); }
EMSCRIPTEN_KEEPALIVE int aether_is_paused() { return g_paused ? 1 : 0; }

EMSCRIPTEN_KEEPALIVE void aether_toggle_pause() { g_paused = !g_paused; }

EMSCRIPTEN_KEEPALIVE void aether_set_paused(int paused) {
    g_paused = (paused != 0);
}

EMSCRIPTEN_KEEPALIVE void aether_seek(float seconds) {
    g_time = clampf(seconds, 0.0f, T_LOOP - 0.0001f);
    g_flash = 0.0f;
}

EMSCRIPTEN_KEEPALIVE void aether_restart() {
    g_time = 0.0f;
    g_paused = false;
    g_flash = 1.0f;
    g_lookHeld = false;
    g_lookTargetYaw = 0.0f;
    g_lookTargetPitch = 0.0f;
}

EMSCRIPTEN_KEEPALIVE void aether_set_speed(float speed) {
    g_speed = clampf(speed, 0.25f, 4.0f);
}

EMSCRIPTEN_KEEPALIVE void aether_look(float dx, float dy, int active) {
    if (active) {
        g_lookHeld = true;
        g_lookTargetYaw = clampf(g_lookTargetYaw + dx, -0.66f, 0.66f);
        g_lookTargetPitch = clampf(g_lookTargetPitch + dy, -0.46f, 0.46f);
    } else {
        g_lookHeld = false;
    }
}

EMSCRIPTEN_KEEPALIVE void aether_resize(int width, int height) {
    if (width > 0 && height > 0) {
        g_gpu.pendingW = width;
        g_gpu.pendingH = height;
    }
}

} // extern "C"

int main() {
    int cw = EM_ASM_INT({
        var c = document.querySelector('#gpu');
        return c ? c.width : 1280;
    });
    int ch = EM_ASM_INT({
        var c = document.querySelector('#gpu');
        return c ? c.height : 720;
    });
    if (cw <= 0) cw = 1280;
    if (ch <= 0) ch = 720;
    g_gpu.pendingW = cw;
    g_gpu.pendingH = ch;

    g_world = new World();
    g_world->build();

    g_gpu.instance = wgpuCreateInstance(nullptr);
    if (!g_gpu.instance) {
        reportError("WebGPU could not be initialized in this browser.");
        return 1;
    }

    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector canvasSource = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    canvasSource.selector = sv("#gpu");
    WGPUSurfaceDescriptor surfDesc = WGPU_SURFACE_DESCRIPTOR_INIT;
    surfDesc.nextInChain = &canvasSource.chain;
    surfDesc.label = sv("Aether Drift canvas");
    g_gpu.surface = wgpuInstanceCreateSurface(g_gpu.instance, &surfDesc);
    if (!g_gpu.surface) {
        reportError("Could not attach to the WebGPU canvas.");
        return 1;
    }

    WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    options.powerPreference = WGPUPowerPreference_HighPerformance;
    options.compatibleSurface = g_gpu.surface;
    options.forceFallbackAdapter = WGPU_FALSE;
    WGPURequestAdapterCallbackInfo ci = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    ci.mode = WGPUCallbackMode_AllowSpontaneous;
    ci.callback = onAdapter;
    wgpuInstanceRequestAdapter(g_gpu.instance, &options, ci);
    return 0;
}
