#include "pookoo/renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "shader_sources.hpp"

namespace pookoo {

namespace {

constexpr int BLOOM_LEVELS = 6;
constexpr uint32_t FRAME_BYTES = 736;
constexpr uint32_t OBJECT_BYTES = 192;
constexpr int ENV_SOURCE_SPEC_SIZE = 256;
constexpr int ENV_SOURCE_DIFF_SIZE = 128;
constexpr int ENV_CUBE_SIZE = 256;
constexpr int ENV_CUBE_MIPS = 6;
constexpr int IRRADIANCE_SIZE = 32;
constexpr WGPUTextureFormat SHADOW_FORMAT = WGPUTextureFormat_Depth32Float;
constexpr WGPUTextureFormat HDR_FORMAT = WGPUTextureFormat_RGBA16Float;
constexpr WGPUTextureFormat VIEWZ_FORMAT = WGPUTextureFormat_R16Float;
constexpr uint32_t SAMPLES = 4;

inline WGPUStringView sv(const char* s) { return WGPUStringView{s, WGPU_STRLEN}; }

std::string toStr(WGPUStringView s) {
    if (!s.data) return {};
    if (s.length == WGPU_STRLEN) return std::string(s.data);
    return std::string(s.data, s.length);
}

void printError(const std::string& msg) {
    std::printf("[Pookoo] %s\n", msg.c_str());
    std::fflush(stdout);
}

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

WGPUBuffer createBuffer(WGPUDevice device, uint64_t size, WGPUBufferUsage usage, const char* label) {
    WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.size = std::max<uint64_t>(4, size);
    desc.usage = usage;
    desc.mappedAtCreation = WGPU_FALSE;
    return wgpuDeviceCreateBuffer(device, &desc);
}

WGPUBuffer createBufferWithData(WGPUDevice device, const void* data, uint64_t size,
                                WGPUBufferUsage usage, const char* label) {
    WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.size = std::max<uint64_t>(4, size);
    desc.usage = usage;
    desc.mappedAtCreation = WGPU_TRUE;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(device, &desc);
    if (buffer) {
        if (data && size > 0) {
            void* dst = wgpuBufferGetMappedRange(buffer, 0, std::max<uint64_t>(4, size));
            if (dst) std::memcpy(dst, data, size);
        }
        wgpuBufferUnmap(buffer);
    }
    return buffer;
}

WGPUTexture createTexture(WGPUDevice device, uint32_t width, uint32_t height, uint32_t layers,
                          WGPUTextureFormat format, WGPUTextureUsage usage,
                          uint32_t mips = 1, uint32_t sampleCount = 1, const char* label = nullptr) {
    WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.usage = usage;
    desc.dimension = WGPUTextureDimension_2D;
    desc.size = WGPU_EXTENT_3D_INIT;
    desc.size.width = width;
    desc.size.height = height;
    desc.size.depthOrArrayLayers = layers;
    desc.format = format;
    desc.mipLevelCount = mips;
    desc.sampleCount = sampleCount;
    return wgpuDeviceCreateTexture(device, &desc);
}

WGPUTexture createTexture3D(WGPUDevice device, uint32_t width, uint32_t height, uint32_t depth,
                            WGPUTextureFormat format, WGPUTextureUsage usage, const char* label = nullptr) {
    WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.usage = usage;
    desc.dimension = WGPUTextureDimension_3D;
    desc.size = WGPU_EXTENT_3D_INIT;
    desc.size.width = width;
    desc.size.height = height;
    desc.size.depthOrArrayLayers = depth;
    desc.format = format;
    desc.mipLevelCount = 1;
    desc.sampleCount = 1;
    return wgpuDeviceCreateTexture(device, &desc);
}

WGPUTextureView createView(WGPUTexture texture) {
    return texture ? wgpuTextureCreateView(texture, nullptr) : nullptr;
}

WGPUTextureView createFaceView(WGPUTexture texture, uint32_t face, uint32_t mip = 0) {
    WGPUTextureViewDescriptor desc = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    desc.dimension = WGPUTextureViewDimension_2D;
    desc.baseArrayLayer = face;
    desc.arrayLayerCount = 1;
    desc.baseMipLevel = mip;
    desc.mipLevelCount = 1;
    return wgpuTextureCreateView(texture, &desc);
}

WGPUTextureView createCubeView(WGPUTexture texture, uint32_t mips) {
    WGPUTextureViewDescriptor desc = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    desc.dimension = WGPUTextureViewDimension_Cube;
    desc.baseArrayLayer = 0;
    desc.arrayLayerCount = 6;
    desc.baseMipLevel = 0;
    desc.mipLevelCount = mips;
    return wgpuTextureCreateView(texture, &desc);
}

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

WGPUBindGroupLayoutEntry uniformEntry(uint32_t binding, WGPUShaderStage visibility) {
    WGPUBindGroupLayoutEntry e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    e.binding = binding;
    e.visibility = visibility;
    e.buffer.type = WGPUBufferBindingType_Uniform;
    e.buffer.hasDynamicOffset = WGPU_FALSE;
    e.buffer.minBindingSize = 0;
    return e;
}

WGPUBindGroupLayoutEntry textureEntry(uint32_t binding, WGPUShaderStage visibility, WGPUTextureViewDimension dim) {
    WGPUBindGroupLayoutEntry e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    e.binding = binding;
    e.visibility = visibility;
    e.texture.sampleType = WGPUTextureSampleType_Float;
    e.texture.viewDimension = dim;
    e.texture.multisampled = WGPU_FALSE;
    return e;
}

WGPUBindGroupLayoutEntry depthTextureEntry(uint32_t binding) {
    WGPUBindGroupLayoutEntry e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    e.binding = binding;
    e.visibility = WGPUShaderStage_Fragment;
    e.texture.sampleType = WGPUTextureSampleType_Depth;
    e.texture.viewDimension = WGPUTextureViewDimension_2D;
    e.texture.multisampled = WGPU_FALSE;
    return e;
}

WGPUBindGroupLayoutEntry samplerEntry(uint32_t binding, WGPUShaderStage visibility, WGPUSamplerBindingType type) {
    WGPUBindGroupLayoutEntry e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    e.binding = binding;
    e.visibility = visibility;
    e.sampler.type = type;
    return e;
}

WGPUBindGroupEntry bufferEntry(uint32_t binding, WGPUBuffer buffer, uint64_t size = WGPU_WHOLE_SIZE) {
    WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
    e.binding = binding;
    e.buffer = buffer;
    e.size = size;
    return e;
}

WGPUBindGroupEntry samplerBinding(uint32_t binding, WGPUSampler sampler) {
    WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
    e.binding = binding;
    e.sampler = sampler;
    return e;
}

WGPUBindGroupEntry textureBinding(uint32_t binding, WGPUTextureView view) {
    WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
    e.binding = binding;
    e.textureView = view;
    return e;
}

WGPUBindGroup createBindGroup(WGPUDevice device, WGPUBindGroupLayout layout,
                              const char* label, const WGPUBindGroupEntry* entries, size_t count) {
    WGPUBindGroupDescriptor desc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    desc.label = sv(label);
    desc.layout = layout;
    desc.entryCount = count;
    desc.entries = entries;
    return wgpuDeviceCreateBindGroup(device, &desc);
}

uint32_t align4(uint32_t n) { return (n + 3u) & ~3u; }

} // namespace

struct Renderer::Impl {
    WGPUDevice device = nullptr;
    WGPUSurface surface = nullptr;
    WGPUQueue queue = nullptr;
    WGPUTextureFormat format = WGPUTextureFormat_BGRA8Unorm;
    uint32_t shadowSize = 4096;
    bool ready = false;

    int renderWidth = 1, renderHeight = 1;
    int outputWidth = 1, outputHeight = 1;

    Scene* scene = nullptr;
    Stats stats;

    WGPUSampler linearSampler = nullptr;
    WGPUSampler shadowSampler = nullptr;
    WGPUSampler repeatSampler = nullptr;

    struct Modules {
        WGPUShaderModule sky = nullptr;
        WGPUShaderModule cloud = nullptr;
        WGPUShaderModule envSource = nullptr;
        WGPUShaderModule envFilter = nullptr;
        WGPUShaderModule materials = nullptr;
        WGPUShaderModule shadow = nullptr;
        WGPUShaderModule particles = nullptr;
        WGPUShaderModule bloom = nullptr;
        WGPUShaderModule composite = nullptr;
    } modules;

    WGPUBindGroupLayout frameLayout = nullptr;
    WGPUBindGroupLayout objectLayout = nullptr;
    WGPUBindGroupLayout shadowLayout = nullptr;
    WGPUBindGroupLayout envSourceLayout = nullptr;
    WGPUBindGroupLayout envFilterLayout = nullptr;
    WGPUBindGroupLayout bloomLayout = nullptr;
    WGPUBindGroupLayout cloudLayout = nullptr;
    WGPUBindGroupLayout compositeLayout = nullptr;

    WGPUPipelineLayout mainPipelineLayout = nullptr;
    WGPUPipelineLayout skyPipelineLayout = nullptr;
    WGPUPipelineLayout shadowPipelineLayout = nullptr;
    WGPUPipelineLayout envSourcePipelineLayout = nullptr;
    WGPUPipelineLayout envFilterPipelineLayout = nullptr;
    WGPUPipelineLayout bloomPipelineLayout = nullptr;
    WGPUPipelineLayout cloudPipelineLayout = nullptr;
    WGPUPipelineLayout compositePipelineLayout = nullptr;

    struct Pipelines {
        WGPURenderPipeline pbr = nullptr;
        WGPURenderPipeline pbrDouble = nullptr;
        WGPURenderPipeline foliage = nullptr;
        WGPURenderPipeline terrain = nullptr;
        WGPURenderPipeline pad = nullptr;
        WGPURenderPipeline water = nullptr;
        WGPURenderPipeline planet = nullptr;
        WGPURenderPipeline atmosphere = nullptr;
        WGPURenderPipeline flame = nullptr;
        WGPURenderPipeline pbrTransparent = nullptr;
        WGPURenderPipeline sky = nullptr;
        WGPURenderPipeline cloud = nullptr;
        WGPURenderPipeline shadow = nullptr;
        WGPURenderPipeline envSource = nullptr;
        WGPURenderPipeline envPrefilter = nullptr;
        WGPURenderPipeline envIrradiance = nullptr;
        WGPURenderPipeline bloomPrefilter = nullptr;
        WGPURenderPipeline bloomDownsample = nullptr;
        WGPURenderPipeline composite = nullptr;
        WGPURenderPipeline particle = nullptr;
    } pipelines;

    WGPUBuffer frameUBO = nullptr;
    WGPUBuffer shadowDataUBO = nullptr;
    WGPUBuffer postUBO = nullptr;
    WGPUBindGroup shadowBindGroup = nullptr;
    WGPUTexture dummyDepth = nullptr;
    WGPUTextureView dummyDepthView = nullptr;
    WGPUTexture shadowTexture = nullptr;
    WGPUTextureView shadowTextureView = nullptr;
    WGPUBindGroup frameBindGroup = nullptr;
    WGPUBindGroup frameBindGroupOpaque = nullptr;

    DefaultTextureSet defaultTextureAssets;
    std::array<WGPUTextureView, 4> defaultTextureViews{};
    WGPUTextureView particleNoiseView = nullptr;
    WGPUTextureView terrainMapView = nullptr;
    WGPUTexture cloudNoise = nullptr;
    WGPUTextureView cloudNoiseView = nullptr;

    std::unordered_map<TextureAsset*, WGPUTextureView> textureCache;

    struct MeshGpu {
        WGPUBuffer positions = nullptr;
        WGPUBuffer normals = nullptr;
        WGPUBuffer uvs = nullptr;
        WGPUBuffer tangents = nullptr;
        WGPUBuffer indexBuffer = nullptr;
        uint32_t indexCount = 0;
        WGPUBuffer objectBuffer = nullptr;
        WGPUBindGroup objectBindGroup = nullptr;
        WGPURenderPipeline pipeline = nullptr;
        std::string pipelineKey;
        bool transparent = false;
        float triangles = 0.0f;
        float boundsCenter[3] = {0, 0, 0};
    };
    std::unordered_map<Mesh*, std::unique_ptr<MeshGpu>> meshCache;
    std::array<float, 48> objectData{};

    struct Targets {
        WGPUTexture msaaColor = nullptr;
        WGPUTexture depth = nullptr;
        WGPUTexture msaaViewZ = nullptr;
        WGPUTexture viewZResolved = nullptr;
        WGPUTexture hdrResolved = nullptr;
        WGPUTextureView msaaColorView = nullptr;
        WGPUTextureView depthView = nullptr;
        WGPUTextureView msaaViewZView = nullptr;
        WGPUTextureView viewZResolvedView = nullptr;
        WGPUTextureView hdrResolvedView = nullptr;
        std::array<WGPUTexture, BLOOM_LEVELS> bloom{};
        std::array<WGPUTextureView, BLOOM_LEVELS> bloomViews{};
        std::array<WGPUBindGroup, BLOOM_LEVELS> bloomBindGroups{};
        std::array<WGPUBuffer, BLOOM_LEVELS> bloomUbos{};
        WGPUBindGroup cloudBindGroup = nullptr;
        WGPUBindGroup compositeBindGroup = nullptr;
    };
    Targets targets;

    struct Env {
        bool valid = false;
        std::string key;
        WGPUTexture specSource = nullptr;
        WGPUTexture diffSource = nullptr;
        WGPUTexture envCube = nullptr;
        WGPUTexture irradiance = nullptr;
        WGPUTextureView envCubeView = nullptr;
        WGPUTextureView irradianceView = nullptr;
        uint32_t maxMip = ENV_CUBE_MIPS - 1;
    } env;

    struct FxGpu {
        FxSystem* system = nullptr;
        WGPUBuffer buffer = nullptr;
        uint64_t byteLength = 0;
    };
    std::vector<FxGpu> fxSystems;

    std::array<float, FRAME_BYTES / 4> frameUboData{};
    std::array<float, 16> shadowData{};
    std::array<float, 16> postData{};
    std::array<float, 8> bloomPrefilterData{};

    // -----------------------------------------------------------------------
    // Setup
    // -----------------------------------------------------------------------

    bool init(const std::function<void(const char*)>& onStage) {
        queue = wgpuDeviceGetQueue(device);
        if (onStage) onStage("compiling shaders");
        modules.sky = compileShader(device, "sky", shaders::kSkyWgsl);
        modules.cloud = compileShader(device, "cloud", shaders::kCloudWgsl);
        modules.envSource = compileShader(device, "env_source", shaders::kEnvSourceWgsl);
        modules.envFilter = compileShader(device, "env_filter", shaders::kEnvFilterWgsl);
        modules.materials = compileShader(device, "materials", shaders::kMaterialsWgsl);
        modules.shadow = compileShader(device, "shadow", shaders::kShadowWgsl);
        modules.particles = compileShader(device, "particles", shaders::kParticlesWgsl);
        modules.bloom = compileShader(device, "bloom", shaders::kBloomWgsl);
        modules.composite = compileShader(device, "composite", shaders::kCompositeWgsl);
        if (!modules.sky || !modules.cloud || !modules.envSource || !modules.envFilter || !modules.materials ||
            !modules.shadow || !modules.particles || !modules.bloom || !modules.composite) {
            return false;
        }
        if (onStage) onStage("building pipelines");
        createSamplers();
        createLayouts();
        createDefaultTextures();
        createCloudNoise();
        particleNoiseView = uploadTexture(particleNoiseTexture());
        terrainMapView = defaultTextureViews[TextureORM];
        createPipelines();
        createFrameResources();
        ready = true;
        return true;
    }

    void createSamplers() {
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

    WGPUBindGroupLayout makeLayout(const char* label, const std::vector<WGPUBindGroupLayoutEntry>& entries) {
        WGPUBindGroupLayoutDescriptor d = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
        d.label = sv(label);
        d.entryCount = entries.size();
        d.entries = entries.data();
        return wgpuDeviceCreateBindGroupLayout(device, &d);
    }

    WGPUPipelineLayout makePipelineLayout(const char* label, std::initializer_list<WGPUBindGroupLayout> layouts) {
        std::vector<WGPUBindGroupLayout> list(layouts);
        WGPUPipelineLayoutDescriptor d = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
        d.label = sv(label);
        d.bindGroupLayoutCount = list.size();
        d.bindGroupLayouts = list.data();
        return wgpuDeviceCreatePipelineLayout(device, &d);
    }

    void createLayouts() {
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

        mainPipelineLayout = makePipelineLayout("pookoo-main-pipeline-layout", {frameLayout, objectLayout});
        skyPipelineLayout = makePipelineLayout("pookoo-sky-pipeline-layout", {frameLayout});
        shadowPipelineLayout = makePipelineLayout("pookoo-shadow-pipeline-layout", {shadowLayout, objectLayout});
        envSourcePipelineLayout = makePipelineLayout("", {envSourceLayout});
        envFilterPipelineLayout = makePipelineLayout("", {envFilterLayout});
        bloomPipelineLayout = makePipelineLayout("", {bloomLayout});
        cloudPipelineLayout = makePipelineLayout("pookoo-cloud-pipeline-layout", {cloudLayout});
        compositePipelineLayout = makePipelineLayout("", {compositeLayout});
    }

    void createDefaultTextures() {
        defaultTextureAssets = defaultTextures();
        defaultTextureViews[TextureBaseColor] = uploadTexture(defaultTextureAssets.baseColor);
        defaultTextureViews[TextureNormal] = uploadTexture(defaultTextureAssets.normal);
        defaultTextureViews[TextureORM] = uploadTexture(defaultTextureAssets.orm);
        defaultTextureViews[TextureEmissive] = uploadTexture(defaultTextureAssets.emissive);
    }

    // -----------------------------------------------------------------------
    // Pipelines
    // -----------------------------------------------------------------------

    WGPURenderPipeline makePipeline(const char* label, WGPUShaderModule vsModule, const char* vsEntry,
                                    WGPUShaderModule fsModule, const char* fsEntry,
                                    WGPUPipelineLayout layout,
                                    const WGPUVertexBufferLayout* buffers, size_t bufferCount,
                                    const WGPUColorTargetState* targets, size_t targetCount,
                                    WGPUTextureFormat depthFormat, bool depthWrite,
                                    WGPUCompareFunction depthCompare, uint32_t sampleCount,
                                    WGPUCullMode cull, int depthBias = 0, float depthBiasSlope = 0.0f) {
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

    static WGPUVertexBufferLayout vertexBufferLayout(uint32_t stride, WGPUVertexStepMode step,
                                                     const WGPUVertexAttribute* attrs, size_t count) {
        WGPUVertexBufferLayout l = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
        l.arrayStride = stride;
        l.stepMode = step;
        l.attributeCount = count;
        l.attributes = attrs;
        return l;
    }

    void createPipelines() {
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

    void createFrameResources() {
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

    void createShadowMap(uint32_t size) {
        if (shadowTexture) wgpuTextureDestroy(shadowTexture);
        if (shadowTextureView) wgpuTextureViewRelease(shadowTextureView);
        shadowSize = size;
        shadowTexture = createTexture(device, size, size, 1, WGPUTextureFormat_Depth32Float,
                                      WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding,
                                      1, 1, "pookoo-shadow-map");
        shadowTextureView = createView(shadowTexture);
        if (frameBindGroup && env.valid) rebuildFrameBindGroup();
    }

    // -----------------------------------------------------------------------
    // Textures and meshes
    // -----------------------------------------------------------------------

    static void downsample(const std::vector<uint8_t>& src, int sw, int sh, std::vector<uint8_t>& dst, int dw, int dh) {
        dst.assign(size_t(dw) * size_t(dh) * 4, 255);
        for (int y = 0; y < dh; y++) {
            const int y0 = std::max(0, std::min(sh - 1, y * sh / dh));
            const int y1 = std::max(y0 + 1, std::min(sh, (y + 1) * sh / dh));
            for (int x = 0; x < dw; x++) {
                const int x0 = std::max(0, std::min(sw - 1, x * sw / dw));
                const int x1 = std::max(x0 + 1, std::min(sw, (x + 1) * sw / dw));
                uint32_t sum[4] = {0, 0, 0, 0};
                uint32_t n = 0;
                for (int sy = y0; sy < y1; sy++) {
                    for (int sx = x0; sx < x1; sx++) {
                        const size_t o = (size_t(sy) * size_t(sw) + size_t(sx)) * 4;
                        if (o + 3 < src.size()) {
                            sum[0] += src[o]; sum[1] += src[o + 1]; sum[2] += src[o + 2]; sum[3] += src[o + 3];
                        }
                        n++;
                    }
                }
                if (n == 0) n = 1;
                const size_t o = (size_t(y) * size_t(dw) + size_t(x)) * 4;
                dst[o] = uint8_t(sum[0] / n);
                dst[o + 1] = uint8_t(sum[1] / n);
                dst[o + 2] = uint8_t(sum[2] / n);
                dst[o + 3] = uint8_t(sum[3] / n);
            }
        }
    }

    WGPUTextureView uploadTexture(TextureAsset* asset) {
        if (!asset) return nullptr;
        auto it = textureCache.find(asset);
        if (it != textureCache.end()) return it->second;
        if (asset->width <= 0 || asset->height <= 0 || asset->pixels.empty()) return nullptr;
        const bool wantMips = asset->mipmaps;
        const uint32_t mipLevels = wantMips
            ? uint32_t(std::floor(std::log2(float(std::max(asset->width, asset->height))))) + 1
            : 1;
        const WGPUTextureFormat texFormat = asset->srgb ? WGPUTextureFormat_RGBA8UnormSrgb
                                                        : WGPUTextureFormat_RGBA8Unorm;
        WGPUTexture texture = createTexture(device, uint32_t(asset->width), uint32_t(asset->height), 1,
            texFormat, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst |
            WGPUTextureUsage_RenderAttachment, mipLevels, 1, asset->label.c_str());
        if (!texture) return nullptr;
        std::vector<uint8_t> level = asset->pixels;
        int w = asset->width, h = asset->height;
        std::vector<uint8_t> next;
        for (uint32_t levelIndex = 0; levelIndex < mipLevels; levelIndex++) {
            if (levelIndex > 0) {
                const int nw = std::max(1, w >> 1);
                const int nh = std::max(1, h >> 1);
                downsample(level, w, h, next, nw, nh);
                level.swap(next);
                w = nw; h = nh;
            }
            WGPUTexelCopyTextureInfo dest = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            dest.texture = texture;
            dest.mipLevel = levelIndex;
            dest.origin = WGPU_ORIGIN_3D_INIT;
            dest.aspect = WGPUTextureAspect_All;
            WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
            layout.offset = 0;
            layout.bytesPerRow = uint32_t(w) * 4;
            layout.rowsPerImage = uint32_t(h);
            WGPUExtent3D extent = WGPU_EXTENT_3D_INIT;
            extent.width = uint32_t(w);
            extent.height = uint32_t(h);
            extent.depthOrArrayLayers = 1;
            wgpuQueueWriteTexture(queue, &dest, level.data(), level.size(), &layout, &extent);
        }
        WGPUTextureView view = createView(texture);
        textureCache[asset] = view;
        return view;
    }

    void createCloudNoise() {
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

    std::array<WGPUTextureView, 4> texturesFor(Material* material) {
        std::array<WGPUTextureView, 4> out{};
        for (int i = 0; i < 4; i++) {
            TextureAsset* a = material ? material->textures[size_t(i)] : nullptr;
            TextureAsset* fallback = nullptr;
            switch (i) {
                case TextureBaseColor: fallback = defaultTextureAssets.baseColor; break;
                case TextureNormal: fallback = defaultTextureAssets.normal; break;
                case TextureORM: fallback = defaultTextureAssets.orm; break;
                default: fallback = defaultTextureAssets.emissive; break;
            }
            out[size_t(i)] = uploadTexture(a ? a : fallback);
        }
        return out;
    }

    std::string pipelineKeyFor(Material* material) {
        if (!material) return "pbr";
        if (material->shader == "flame") return "flame";
        if (material->shader == "atmosphere") return "atmosphere";
        if (material->transparent) return "pbrTransparent";
        if (material->shader == "foliage") return "foliage";
        if (material->shader == "terrain") return "terrain";
        if (material->shader == "pad") return "pad";
        if (material->shader == "water") return "water";
        if (material->shader == "planet") return "planet";
        return material->side == "double" ? "pbrDouble" : "pbr";
    }

    WGPURenderPipeline pipelineFor(const std::string& key) {
        if (key == "flame") return pipelines.flame;
        if (key == "atmosphere") return pipelines.atmosphere;
        if (key == "pbrTransparent") return pipelines.pbrTransparent;
        if (key == "foliage") return pipelines.foliage;
        if (key == "terrain") return pipelines.terrain;
        if (key == "pad") return pipelines.pad;
        if (key == "water") return pipelines.water;
        if (key == "planet") return pipelines.planet;
        if (key == "pbrDouble") return pipelines.pbrDouble;
        return pipelines.pbr;
    }

    void packObject(Mesh* mesh, std::array<float, 48>& out) {
        out.fill(0.0f);
        Material* mat = mesh->material;
        const Mat4& model = mesh->matrixWorld;
        for (int i = 0; i < 16; i++) out[size_t(i)] = model[i];
        const auto nm = m4NormalMatrixPadded(model);
        for (int i = 0; i < 12; i++) out[size_t(16 + i)] = nm[size_t(i)];
        if (mat) {
            out[28] = mat->color.x; out[29] = mat->color.y; out[30] = mat->color.z;
            out[31] = mat->opacity;
            out[32] = mat->emissive.x; out[33] = mat->emissive.y; out[34] = mat->emissive.z;
            out[35] = mat->emissiveIntensity;
            out[36] = mat->metallic; out[37] = mat->roughness; out[38] = 1.0f; out[39] = mat->clearcoat;
            out[40] = mat->clearcoatRoughness; out[41] = mat->detailStrength; out[42] = mat->detailScale;
            out[43] = mat->alphaTest;
            out[44] = mat->params[0]; out[45] = mat->params[1]; out[46] = mat->params[2];
            const bool standard = mat->shader == "pbr" || mat->shader == "foliage" || mat->shader.empty();
            out[47] = standard ? mat->lodBias : mat->params[3];
        } else {
            out[28] = 1; out[29] = 1; out[30] = 1; out[31] = 1;
            out[37] = 0.5f; out[38] = 1.0f; out[40] = 0.08f; out[42] = 8.0f;
        }
    }

    void writeObjectBuffer(Mesh* mesh, MeshGpu& gpu) {
        packObject(mesh, objectData);
        wgpuQueueWriteBuffer(queue, gpu.objectBuffer, 0, objectData.data(), OBJECT_BYTES);
    }

    MeshGpu& ensureMesh(Mesh* mesh) {
        auto it = meshCache.find(mesh);
        if (it != meshCache.end()) return *it->second;
        auto gpuPtr = std::make_unique<MeshGpu>();
        MeshGpu& g = *gpuPtr;
        Geometry* geo = mesh->geometry;
        if (geo) {
            auto uploadFloats = [&](const std::vector<float>& data, const char* label) -> WGPUBuffer {
                const uint64_t bytes = std::max<uint64_t>(4, align4(uint32_t(data.size() * sizeof(float))));
                WGPUBuffer b = createBuffer(device, bytes, WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst, label);
                if (b && !data.empty()) wgpuQueueWriteBuffer(queue, b, 0, data.data(), data.size() * sizeof(float));
                return b;
            };
            g.positions = uploadFloats(geo->positions, "pookoo-mesh-positions");
            g.normals = uploadFloats(geo->normals, "pookoo-mesh-normals");
            g.uvs = uploadFloats(geo->uvs, "pookoo-mesh-uvs");
            g.tangents = uploadFloats(geo->tangents, "pookoo-mesh-tangents");
            const uint64_t ibytes = std::max<uint64_t>(4, align4(uint32_t(geo->indices.size() * sizeof(uint32_t))));
            g.indexBuffer = createBuffer(device, ibytes, WGPUBufferUsage_Index | WGPUBufferUsage_CopyDst, "pookoo-mesh-index");
            if (g.indexBuffer && !geo->indices.empty()) {
                wgpuQueueWriteBuffer(queue, g.indexBuffer, 0, geo->indices.data(), geo->indices.size() * sizeof(uint32_t));
            }
            g.indexCount = uint32_t(geo->indices.size());
            g.triangles = float(geo->indices.size()) / 3.0f;
            if (geo->hasBounds) {
                g.boundsCenter[0] = (geo->bounds.min.x + geo->bounds.max.x) * 0.5f;
                g.boundsCenter[1] = (geo->bounds.min.y + geo->bounds.max.y) * 0.5f;
                g.boundsCenter[2] = (geo->bounds.min.z + geo->bounds.max.z) * 0.5f;
            }
        }
        g.objectBuffer = createBuffer(device, OBJECT_BYTES, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, "pookoo-object");
        writeObjectBuffer(mesh, g);
        const auto tex = texturesFor(mesh->material);
        WGPUBindGroupEntry entries[6] = {
            bufferEntry(0, g.objectBuffer, OBJECT_BYTES),
            samplerBinding(1, linearSampler),
            textureBinding(2, tex[size_t(TextureBaseColor)]),
            textureBinding(3, tex[size_t(TextureNormal)]),
            textureBinding(4, tex[size_t(TextureORM)]),
            textureBinding(5, tex[size_t(TextureEmissive)]),
        };
        g.objectBindGroup = createBindGroup(device, objectLayout, "pookoo-object-bind", entries, 6);
        g.pipelineKey = pipelineKeyFor(mesh->material);
        g.pipeline = pipelineFor(g.pipelineKey);
        g.transparent = mesh->material ? mesh->material->transparent : false;
        MeshGpu* raw = gpuPtr.get();
        meshCache[mesh] = std::move(gpuPtr);
        return *raw;
    }

    void updateDynamicMeshes(Scene* s) {
        for (Mesh* mesh : s->meshes()) {
            if (!mesh->dynamic) continue;
            MeshGpu& g = ensureMesh(mesh);
            writeObjectBuffer(mesh, g);
        }
    }

    // -----------------------------------------------------------------------
    // Environment bake
    // -----------------------------------------------------------------------

    std::array<float, 40> envParamsArray(Scene* s, int face, float eyeHeight, float diskScale) {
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

    WGPUBuffer makeSmallUniform(const void* data, uint32_t bytes, const char* label) {
        WGPUBuffer buffer = createBufferWithData(device, data, bytes,
            WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, label);
        return buffer;
    }

    WGPUTexture makeCubeTexture(uint32_t size, uint32_t mips, const char* label) {
        return createTexture(device, size, size, 6, WGPUTextureFormat_RGBA16Float,
                             WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding,
                             mips, 1, label);
    }

    void beginEnvPass(WGPUCommandEncoder encoder, WGPUTextureView view) {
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

    void bakeEnvironment(Scene* s) {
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

    void rebuildFrameBindGroup() {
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

    // -----------------------------------------------------------------------
    // Scene setup and fx
    // -----------------------------------------------------------------------

    void prepareFx(Scene* s) {
        for (FxGpu& f : fxSystems) {
            if (f.buffer) wgpuBufferDestroy(f.buffer);
        }
        fxSystems.clear();
        for (FxSystem* sys : s->fx) {
            if (!sys || sys->count <= 0 || sys->instances.empty()) continue;
            FxGpu g;
            g.system = sys;
            g.byteLength = std::max<uint64_t>(4, align4(uint32_t(sys->instances.size() * sizeof(float))));
            g.buffer = createBufferWithData(device, sys->instances.data(),
                sys->instances.size() * sizeof(float),
                WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst, "pookoo-fx");
            fxSystems.push_back(g);
        }
    }

    void updateDynamicFx() {
        for (FxGpu& f : fxSystems) {
            if (!f.system || !f.system->dynamic || f.system->instances.empty()) continue;
            const size_t bytes = std::min<size_t>(f.system->instances.size() * sizeof(float), f.byteLength);
            wgpuQueueWriteBuffer(queue, f.buffer, 0, f.system->instances.data(), bytes);
        }
    }

    void setScene(Scene* s) {
        if (!ready) return;
        scene = s;
        s->updateWorld();
        for (Mesh* mesh : s->meshes()) ensureMesh(mesh);
        terrainMapView = s->terrainMap ? uploadTexture(s->terrainMap) : defaultTextureViews[TextureORM];
        prepareFx(s);
        bakeEnvironment(s);
        rebuildFrameBindGroup();
    }

    // -----------------------------------------------------------------------
    // Targets and resize
    // -----------------------------------------------------------------------

    void destroyTargets() {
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

    void createTargets() {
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

    // -----------------------------------------------------------------------
    // Per-frame uniforms
    // -----------------------------------------------------------------------

    struct ShadowFit { Mat4 viewProj; Mat4 lightView; float near; float far; };

    ShadowFit fitShadow(Scene* s) {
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

    void writeCameraFrame(Scene* s, PerspectiveCamera& cam, const ShadowFit& shadow) {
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

    void writeShadowFrame(const ShadowFit& shadow) {
        for (int i = 0; i < 16; i++) shadowData[size_t(i)] = shadow.viewProj[i];
        wgpuQueueWriteBuffer(queue, shadowDataUBO, 0, shadowData.data(), 64);
    }

    void writePostFrame(Scene* s, PerspectiveCamera& cam) {
        const PostSettings& post = s->post;
        float* d = postData.data();
        d[0] = post.exposure; d[1] = post.bloomIntensity; d[2] = post.saturation; d[3] = post.contrast;
        d[4] = post.vignette; d[5] = post.grain; d[6] = post.chromaticAberration; d[7] = post.flare;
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
        wgpuQueueWriteBuffer(queue, postUBO, 0, d, 64);
    }

    void updateBloomPrefilter(Scene* s) {
        if (!targets.bloomUbos[0]) return;
        bloomPrefilterData[0] = 1.0f / float(renderWidth);
        bloomPrefilterData[1] = 1.0f / float(renderHeight);
        bloomPrefilterData[2] = s->post.bloomThreshold;
        bloomPrefilterData[3] = s->post.bloomKnee;
        bloomPrefilterData[4] = 0; bloomPrefilterData[5] = 0; bloomPrefilterData[6] = 0; bloomPrefilterData[7] = 0;
        wgpuQueueWriteBuffer(queue, targets.bloomUbos[0], 0, bloomPrefilterData.data(), 32);
    }

    // -----------------------------------------------------------------------
    // Render
    // -----------------------------------------------------------------------

    struct DrawItem { Mesh* mesh; MeshGpu* gpu; };

    void render(Scene* s) {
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
};

// ---------------------------------------------------------------------------
// Public facade
// ---------------------------------------------------------------------------

Renderer::Renderer(WGPUDevice device, WGPUSurface surface, WGPUTextureFormat format, uint32_t shadowSize)
    : impl_(std::make_unique<Impl>()) {
    impl_->device = device;
    impl_->surface = surface;
    impl_->format = format;
    impl_->shadowSize = shadowSize;
}

Renderer::~Renderer() = default;

bool Renderer::init(const std::function<void(const char*)>& onStage) { return impl_->init(onStage); }
void Renderer::setScene(Scene* scene) { impl_->setScene(scene); }
void Renderer::resize(int rw, int rh, int ow, int oh) {
    impl_->renderWidth = std::max(2, rw);
    impl_->renderHeight = std::max(2, rh);
    impl_->outputWidth = std::max(2, ow);
    impl_->outputHeight = std::max(2, oh);
    impl_->createTargets();
}
void Renderer::render(Scene* scene) { impl_->render(scene); }
void Renderer::setShadowMapSize(uint32_t size) {
    if (size != impl_->shadowSize) impl_->createShadowMap(size);
}
bool Renderer::ready() const { return impl_->ready; }
uint32_t Renderer::shadowSize() const { return impl_->shadowSize; }
const Renderer::Stats& Renderer::stats() const { return impl_->stats; }
int Renderer::renderWidth() const { return impl_->renderWidth; }
int Renderer::renderHeight() const { return impl_->renderHeight; }
int Renderer::outputWidth() const { return impl_->outputWidth; }
int Renderer::outputHeight() const { return impl_->outputHeight; }

} // namespace pookoo
