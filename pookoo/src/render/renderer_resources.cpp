#include "renderer_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace pookoo {

using namespace render_detail;

// ---------------------------------------------------------------------------
// Generic GPU object creation and bind group entry builders
// ---------------------------------------------------------------------------

namespace render_detail {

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
                          uint32_t mips, uint32_t sampleCount, const char* label) {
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
                            WGPUTextureFormat format, WGPUTextureUsage usage, const char* label) {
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

WGPUTextureView createFaceView(WGPUTexture texture, uint32_t face, uint32_t mip) {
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

WGPUBindGroupEntry bufferEntry(uint32_t binding, WGPUBuffer buffer, uint64_t size) {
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

} // namespace render_detail

// ---------------------------------------------------------------------------
// Texture upload
// ---------------------------------------------------------------------------

void Renderer::Impl::downsample(const std::vector<uint8_t>& src, int sw, int sh,
                                std::vector<uint8_t>& dst, int dw, int dh) {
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

WGPUTextureView Renderer::Impl::uploadTexture(TextureAsset* asset) {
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

void Renderer::Impl::createDefaultTextures() {
    defaultTextureAssets = defaultTextures();
    defaultTextureViews[TextureBaseColor] = uploadTexture(defaultTextureAssets.baseColor);
    defaultTextureViews[TextureNormal] = uploadTexture(defaultTextureAssets.normal);
    defaultTextureViews[TextureORM] = uploadTexture(defaultTextureAssets.orm);
    defaultTextureViews[TextureEmissive] = uploadTexture(defaultTextureAssets.emissive);
}

// ---------------------------------------------------------------------------
// Materials and meshes
// ---------------------------------------------------------------------------

std::array<WGPUTextureView, 4> Renderer::Impl::texturesFor(Material* material) {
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

std::string Renderer::Impl::pipelineKeyFor(Material* material) {
    if (!material) return "pbr";
    if (material->shader == "flame") return "flame";
    if (material->shader == "plume") return "plume";
    if (material->shader == "atmosphere") return "atmosphere";
    if (material->transparent) return "pbrTransparent";
    if (material->shader == "foliage") return "foliage";
    if (material->shader == "terrain") return "terrain";
    if (material->shader == "pad") return "pad";
    if (material->shader == "water") return "water";
    if (material->shader == "planet") return "planet";
    return material->side == "double" ? "pbrDouble" : "pbr";
}

WGPURenderPipeline Renderer::Impl::pipelineFor(const std::string& key) {
    if (key == "flame") return pipelines.flame;
    if (key == "plume") return pipelines.plume;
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

void Renderer::Impl::packObject(Mesh* mesh, std::array<float, 48>& out) {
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

void Renderer::Impl::writeObjectBuffer(Mesh* mesh, MeshGpu& gpu) {
    packObject(mesh, objectData);
    wgpuQueueWriteBuffer(queue, gpu.objectBuffer, 0, objectData.data(), OBJECT_BYTES);
}

Renderer::Impl::MeshGpu& Renderer::Impl::ensureMesh(Mesh* mesh) {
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

void Renderer::Impl::updateDynamicMeshes(Scene* s) {
    for (Mesh* mesh : s->meshes()) {
        if (!mesh->dynamic) continue;
        MeshGpu& g = ensureMesh(mesh);
        writeObjectBuffer(mesh, g);
    }
}

// ---------------------------------------------------------------------------
// Environment / IBL helper resources
// ---------------------------------------------------------------------------

WGPUBuffer Renderer::Impl::makeSmallUniform(const void* data, uint32_t bytes, const char* label) {
    WGPUBuffer buffer = createBufferWithData(device, data, bytes,
        WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst, label);
    return buffer;
}

WGPUTexture Renderer::Impl::makeCubeTexture(uint32_t size, uint32_t mips, const char* label) {
    return createTexture(device, size, size, 6, WGPUTextureFormat_RGBA16Float,
                         WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding,
                         mips, 1, label);
}

// ---------------------------------------------------------------------------
// FX instancing buffers
// ---------------------------------------------------------------------------

void Renderer::Impl::prepareFx(Scene* s) {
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

void Renderer::Impl::updateDynamicFx() {
    for (FxGpu& f : fxSystems) {
        if (!f.system || !f.system->dynamic || f.system->instances.empty()) continue;
        const size_t bytes = std::min<size_t>(f.system->instances.size() * sizeof(float), f.byteLength);
        wgpuQueueWriteBuffer(queue, f.buffer, 0, f.system->instances.data(), bytes);
    }
}

// ---------------------------------------------------------------------------
// Scene setup
// ---------------------------------------------------------------------------

void Renderer::Impl::setScene(Scene* s) {
    if (!ready) return;
    scene = s;
    s->updateWorld();
    for (Mesh* mesh : s->meshes()) ensureMesh(mesh);
    terrainMapView = s->terrainMap ? uploadTexture(s->terrainMap) : defaultTextureViews[TextureORM];
    prepareFx(s);
    bakeEnvironment(s);
    rebuildFrameBindGroup();
}

} // namespace pookoo
