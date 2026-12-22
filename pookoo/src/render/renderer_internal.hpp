// Pookoo C++ — private renderer implementation shared by the renderer translation units.
//
// This header is not part of the public engine API. It declares Renderer::Impl
// (the PIMPL behind pookoo/renderer.hpp) plus the small GPU/diagnostic helpers
// that the renderer .cpp files share. Implementations are split by concern:
//
//   renderer.cpp               public facade, constructor/destructor, init orchestration
//   renderer_pipelines.cpp     shader modules, samplers, layouts, pipelines
//   renderer_resources.cpp     textures, meshes, FX buffers, scene upload
//   renderer_targets.cpp       frame resources, shadow map, MSAA/HDR/bloom targets
//   renderer_environment.cpp   environment params, IBL bake, frame bind groups
//   renderer_clouds.cpp        tileable cloud noise volume
//   renderer_frame.cpp         shadow fit, per-frame uniforms, frame submission
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "pookoo/renderer.hpp"

namespace pookoo {

namespace render_detail {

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

// Diagnostics and strings (renderer_pipelines.cpp).
WGPUStringView sv(const char* s);
std::string toStr(WGPUStringView s);
void printError(const std::string& msg);

// Shader modules (renderer_pipelines.cpp).
WGPUShaderModule compileShader(WGPUDevice device, const char* label, const char* code);

// Generic GPU object creation (renderer_resources.cpp).
WGPUBuffer createBuffer(WGPUDevice device, uint64_t size, WGPUBufferUsage usage, const char* label);
WGPUBuffer createBufferWithData(WGPUDevice device, const void* data, uint64_t size,
                                WGPUBufferUsage usage, const char* label);
WGPUTexture createTexture(WGPUDevice device, uint32_t width, uint32_t height, uint32_t layers,
                          WGPUTextureFormat format, WGPUTextureUsage usage,
                          uint32_t mips = 1, uint32_t sampleCount = 1, const char* label = nullptr);
WGPUTexture createTexture3D(WGPUDevice device, uint32_t width, uint32_t height, uint32_t depth,
                            WGPUTextureFormat format, WGPUTextureUsage usage, const char* label = nullptr);
WGPUTextureView createView(WGPUTexture texture);
WGPUTextureView createFaceView(WGPUTexture texture, uint32_t face, uint32_t mip = 0);
WGPUTextureView createCubeView(WGPUTexture texture, uint32_t mips);

// Bind group layout / bind group entry builders (renderer_resources.cpp).
WGPUBindGroupLayoutEntry uniformEntry(uint32_t binding, WGPUShaderStage visibility);
WGPUBindGroupLayoutEntry textureEntry(uint32_t binding, WGPUShaderStage visibility, WGPUTextureViewDimension dim);
WGPUBindGroupLayoutEntry depthTextureEntry(uint32_t binding);
WGPUBindGroupLayoutEntry samplerEntry(uint32_t binding, WGPUShaderStage visibility, WGPUSamplerBindingType type);
WGPUBindGroupEntry bufferEntry(uint32_t binding, WGPUBuffer buffer, uint64_t size = WGPU_WHOLE_SIZE);
WGPUBindGroupEntry samplerBinding(uint32_t binding, WGPUSampler sampler);
WGPUBindGroupEntry textureBinding(uint32_t binding, WGPUTextureView view);
WGPUBindGroup createBindGroup(WGPUDevice device, WGPUBindGroupLayout layout,
                              const char* label, const WGPUBindGroupEntry* entries, size_t count);
uint32_t align4(uint32_t n);

} // namespace render_detail

// Private implementation of Renderer. Defined here so the renderer translation
// units can define its member functions out-of-line; it is never exposed
// through the public headers.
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
        WGPUShaderModule overlay = nullptr;
    } modules;

    WGPUBindGroupLayout frameLayout = nullptr;
    WGPUBindGroupLayout objectLayout = nullptr;
    WGPUBindGroupLayout shadowLayout = nullptr;
    WGPUBindGroupLayout envSourceLayout = nullptr;
    WGPUBindGroupLayout envFilterLayout = nullptr;
    WGPUBindGroupLayout bloomLayout = nullptr;
    WGPUBindGroupLayout cloudLayout = nullptr;
    WGPUBindGroupLayout compositeLayout = nullptr;
    WGPUBindGroupLayout uiLayout = nullptr;

    WGPUPipelineLayout mainPipelineLayout = nullptr;
    WGPUPipelineLayout skyPipelineLayout = nullptr;
    WGPUPipelineLayout shadowPipelineLayout = nullptr;
    WGPUPipelineLayout envSourcePipelineLayout = nullptr;
    WGPUPipelineLayout envFilterPipelineLayout = nullptr;
    WGPUPipelineLayout bloomPipelineLayout = nullptr;
    WGPUPipelineLayout cloudPipelineLayout = nullptr;
    WGPUPipelineLayout compositePipelineLayout = nullptr;
    WGPUPipelineLayout uiPipelineLayout = nullptr;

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
        WGPURenderPipeline plume = nullptr;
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
        WGPURenderPipeline overlay = nullptr;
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

    // In-engine HUD overlay (RGBA8 display-referred image, straight alpha).
    WGPUTexture uiTexture = nullptr;
    WGPUTextureView uiTextureView = nullptr;
    WGPUBindGroup uiBindGroup = nullptr;
    int uiWidth = 0;
    int uiHeight = 0;
    bool uiVisible = false;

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
        std::array<WGPUTexture, render_detail::BLOOM_LEVELS> bloom{};
        std::array<WGPUTextureView, render_detail::BLOOM_LEVELS> bloomViews{};
        std::array<WGPUBindGroup, render_detail::BLOOM_LEVELS> bloomBindGroups{};
        std::array<WGPUBuffer, render_detail::BLOOM_LEVELS> bloomUbos{};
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
        uint32_t maxMip = uint32_t(render_detail::ENV_CUBE_MIPS - 1);
    } env;

    struct FxGpu {
        FxSystem* system = nullptr;
        WGPUBuffer buffer = nullptr;
        uint64_t byteLength = 0;
    };
    std::vector<FxGpu> fxSystems;

    std::array<float, render_detail::FRAME_BYTES / 4> frameUboData{};
    std::array<float, 16> shadowData{};
    std::array<float, 16> postData{};
    std::array<float, 8> bloomPrefilterData{};
    float sunScreenU = -10.0f;
    float sunScreenV = -10.0f;
    float sunScreenRadius = 0.0f;

    // Init orchestration (renderer.cpp).
    bool init(const std::function<void(const char*)>& onStage);

    // Pipelines: shader modules, samplers, layouts, pipelines (renderer_pipelines.cpp).
    void compileShaders();
    void createSamplers();
    WGPUBindGroupLayout makeLayout(const char* label, const std::vector<WGPUBindGroupLayoutEntry>& entries);
    WGPUPipelineLayout makePipelineLayout(const char* label, std::initializer_list<WGPUBindGroupLayout> layouts);
    void createLayouts();
    WGPURenderPipeline makePipeline(const char* label, WGPUShaderModule vsModule, const char* vsEntry,
                                    WGPUShaderModule fsModule, const char* fsEntry,
                                    WGPUPipelineLayout layout,
                                    const WGPUVertexBufferLayout* buffers, size_t bufferCount,
                                    const WGPUColorTargetState* targets, size_t targetCount,
                                    WGPUTextureFormat depthFormat, bool depthWrite,
                                    WGPUCompareFunction depthCompare, uint32_t sampleCount,
                                    WGPUCullMode cull, int depthBias = 0, float depthBiasSlope = 0.0f);
    static WGPUVertexBufferLayout vertexBufferLayout(uint32_t stride, WGPUVertexStepMode step,
                                                     const WGPUVertexAttribute* attrs, size_t count);
    void createPipelines();

    // Scene resources: textures, meshes, FX, environment upload (renderer_resources.cpp).
    static void downsample(const std::vector<uint8_t>& src, int sw, int sh, std::vector<uint8_t>& dst,
                           int dw, int dh);
    WGPUTextureView uploadTexture(TextureAsset* asset);
    void createDefaultTextures();
    std::array<WGPUTextureView, 4> texturesFor(Material* material);
    std::string pipelineKeyFor(Material* material);
    WGPURenderPipeline pipelineFor(const std::string& key);
    void packObject(Mesh* mesh, std::array<float, 48>& out);
    void writeObjectBuffer(Mesh* mesh, MeshGpu& gpu);
    MeshGpu& ensureMesh(Mesh* mesh);
    void updateDynamicMeshes(Scene* s);
    WGPUBuffer makeSmallUniform(const void* data, uint32_t bytes, const char* label);
    WGPUTexture makeCubeTexture(uint32_t size, uint32_t mips, const char* label);
    void prepareFx(Scene* s);
    void updateDynamicFx();
    void setScene(Scene* s);

    // Frame resources and render targets (renderer_targets.cpp).
    void createFrameResources();
    void createShadowMap(uint32_t size);
    void destroyTargets();
    void createTargets();

    // Environment params, IBL bake, frame bind groups (renderer_environment.cpp).
    std::array<float, 40> envParamsArray(Scene* s, int face, float eyeHeight, float diskScale);
    void beginEnvPass(WGPUCommandEncoder encoder, WGPUTextureView view);
    void bakeEnvironment(Scene* s);
    void rebuildFrameBindGroup();

    // Volumetric cloud noise volume (renderer_clouds.cpp).
    void createCloudNoise();

    // Per-frame uniforms and submission (renderer_frame.cpp).
    struct ShadowFit { Mat4 viewProj; Mat4 lightView; float near; float far; };
    ShadowFit fitShadow(Scene* s);
    void writeCameraFrame(Scene* s, PerspectiveCamera& cam, const ShadowFit& shadow);
    void writeShadowFrame(const ShadowFit& shadow);
    void writePostFrame(Scene* s, PerspectiveCamera& cam);
    void updateBloomPrefilter(Scene* s);
    struct DrawItem { Mesh* mesh; MeshGpu* gpu; };
    void render(Scene* s);
};

} // namespace pookoo
