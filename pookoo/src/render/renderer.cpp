// Pookoo C++ — public renderer facade and initialization orchestration.
//
// The implementation is split across the renderer*.cpp translation units; see
// renderer_internal.hpp for the private Renderer::Impl declaration and the
// division of responsibilities.
#include "renderer_internal.hpp"

#include <algorithm>
#include <functional>
#include <memory>

namespace pookoo {

// ---------------------------------------------------------------------------
// Internal initialization
// ---------------------------------------------------------------------------

bool Renderer::Impl::init(const std::function<void(const char*)>& onStage) {
    queue = wgpuDeviceGetQueue(device);
    if (onStage) onStage("compiling shaders");
    compileShaders();
    if (!modules.sky || !modules.cloud || !modules.envSource || !modules.envFilter || !modules.materials ||
        !modules.shadow || !modules.particles || !modules.bloom || !modules.composite || !modules.overlay) {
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
void Renderer::setUiImage(const uint8_t* rgba, int width, int height) {
    if (!impl_ || !impl_->ready) return;
    Impl* im = impl_.get();
    if (!rgba || width <= 0 || height <= 0) {
        im->uiVisible = false;
        return;
    }
    if (!im->uiTexture || im->uiWidth != width || im->uiHeight != height) {
        if (im->uiBindGroup) wgpuBindGroupRelease(im->uiBindGroup);
        if (im->uiTextureView) wgpuTextureViewRelease(im->uiTextureView);
        if (im->uiTexture) wgpuTextureRelease(im->uiTexture);
        im->uiBindGroup = nullptr;
        im->uiTextureView = nullptr;
        im->uiTexture = render_detail::createTexture(im->device, uint32_t(width), uint32_t(height), 1,
            WGPUTextureFormat_RGBA8Unorm,
            WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst, 1, 1, "pookoo-ui-overlay");
        if (!im->uiTexture) return;
        im->uiTextureView = render_detail::createView(im->uiTexture);
        WGPUBindGroupEntry entries[2] = {
            render_detail::textureBinding(0, im->uiTextureView),
            render_detail::samplerBinding(1, im->linearSampler),
        };
        im->uiBindGroup = render_detail::createBindGroup(im->device, im->uiLayout,
            "pookoo-ui-bind", entries, 2);
        if (!im->uiBindGroup) return;
        im->uiWidth = width;
        im->uiHeight = height;
    }
    WGPUTexelCopyTextureInfo dest = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dest.texture = im->uiTexture;
    dest.mipLevel = 0;
    dest.origin = WGPU_ORIGIN_3D_INIT;
    dest.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.offset = 0;
    layout.bytesPerRow = uint32_t(width) * 4;
    layout.rowsPerImage = uint32_t(height);
    WGPUExtent3D extent = WGPU_EXTENT_3D_INIT;
    extent.width = uint32_t(width);
    extent.height = uint32_t(height);
    extent.depthOrArrayLayers = 1;
    wgpuQueueWriteTexture(im->queue, &dest, rgba, size_t(width) * size_t(height) * 4, &layout, &extent);
    im->uiVisible = true;
}

void Renderer::setUiVisible(bool visible) {
    if (impl_) impl_->uiVisible = visible && impl_->uiBindGroup != nullptr;
}

bool Renderer::uiVisible() const {
    return impl_ && impl_->uiVisible;
}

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
