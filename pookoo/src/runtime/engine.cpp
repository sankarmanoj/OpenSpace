#include "pookoo/engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <emscripten.h>
#include <emscripten/eventloop.h>
#include <emscripten/html5.h>

namespace pookoo {

namespace {

inline WGPUStringView sv(const char* s) { return WGPUStringView{s, WGPU_STRLEN}; }

std::string toStr(WGPUStringView s) {
    if (!s.data) return {};
    if (s.length == WGPU_STRLEN) return std::string(s.data);
    return std::string(s.data, s.length);
}

double nowMs() { return emscripten_get_now(); }

WGPUTextureFormat pickSurfaceFormat(WGPUSurface surface, WGPUAdapter adapter) {
    WGPUTextureFormat chosen = WGPUTextureFormat_BGRA8Unorm;
    WGPUSurfaceCapabilities caps = WGPU_SURFACE_CAPABILITIES_INIT;
    if (wgpuSurfaceGetCapabilities(surface, adapter, &caps) == WGPUStatus_Success) {
        bool found = false;
        for (size_t i = 0; i < caps.formatCount; i++) {
            if (caps.formats[i] == WGPUTextureFormat_BGRA8Unorm) {
                chosen = caps.formats[i];
                found = true;
                break;
            }
        }
        if (!found) {
            for (size_t i = 0; i < caps.formatCount; i++) {
                if (caps.formats[i] == WGPUTextureFormat_RGBA8Unorm) {
                    chosen = caps.formats[i];
                    found = true;
                    break;
                }
            }
        }
        if (!found && caps.formatCount > 0) chosen = caps.formats[0];
        wgpuSurfaceCapabilitiesFreeMembers(caps);
    }
    return chosen;
}

} // namespace

const std::vector<QualityPreset>& qualityPresets() {
    static const std::vector<QualityPreset> presets = {
        {"cinematic", "Cinematic", 1.12f, 1.6f, 2600000, 4096, 3400000},
        {"high", "High", 1.0f, 2.0f, 2400000, 4096, 2400000},
        {"balanced", "Balanced", 0.86f, 1.5f, 1700000, 2048, 1500000},
        {"performance", "Performance", 0.72f, 1.25f, 1000000, 1024, 650000},
    };
    return presets;
}

const QualityPreset* qualityPreset(const std::string& name) {
    for (const QualityPreset& p : qualityPresets()) {
        if (p.name == name) return &p;
    }
    return nullptr;
}

Engine::Engine(const std::string& canvasSelector, const std::string& qualityName, EngineCallbacks callbacks)
    : canvasSelector_(canvasSelector), qualityName_(qualityName), callbacks_(std::move(callbacks)) {
    const QualityPreset* p = qualityPreset(qualityName);
    if (!p) {
        qualityName_ = "high";
        p = qualityPreset("high");
    }
    quality_ = *p;
}

Engine::~Engine() { stopBackgroundTimer(); }

void Engine::error(const std::string& message) {
    std::printf("[Pookoo] %s\n", message.c_str());
    std::fflush(stdout);
    if (onError_) onError_(message);
}

void Engine::init(std::function<void()> onReady, std::function<void(const std::string&)> onError) {
    onReady_ = std::move(onReady);
    onError_ = std::move(onError);

    instance_ = wgpuCreateInstance(nullptr);
    if (!instance_) {
        error("WebGPU could not be initialized in this browser.");
        return;
    }

    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector canvasSource = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    canvasSource.selector = sv(canvasSelector_.c_str());
    WGPUSurfaceDescriptor surfDesc = WGPU_SURFACE_DESCRIPTOR_INIT;
    surfDesc.nextInChain = &canvasSource.chain;
    surfDesc.label = sv("Pookoo canvas");
    surface_ = wgpuInstanceCreateSurface(instance_, &surfDesc);
    if (!surface_) {
        error("Could not attach to the WebGPU canvas.");
        return;
    }

    WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    options.powerPreference = WGPUPowerPreference_HighPerformance;
    options.compatibleSurface = surface_;
    options.forceFallbackAdapter = WGPU_FALSE;
    WGPURequestAdapterCallbackInfo ci = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    ci.mode = WGPUCallbackMode_AllowSpontaneous;
    ci.callback = Engine::onAdapter;
    ci.userdata1 = this;
    wgpuInstanceRequestAdapter(instance_, &options, ci);
}

void Engine::onAdapter(WGPURequestAdapterStatus status, WGPUAdapter adapter,
                       WGPUStringView message, void* userdata1, void*) {
    Engine* self = static_cast<Engine*>(userdata1);
    if (!self) return;
    if (status != WGPURequestAdapterStatus_Success || !adapter) {
        self->error("WebGPU is not available on this browser or GPU: " + toStr(message));
        return;
    }
    self->adapter_ = adapter;
    self->format_ = pickSurfaceFormat(self->surface_, adapter);

    WGPUDeviceDescriptor desc = WGPU_DEVICE_DESCRIPTOR_INIT;
    desc.label = sv("Pookoo Engine");
    desc.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
    desc.deviceLostCallbackInfo.callback = Engine::onDeviceLost;
    desc.deviceLostCallbackInfo.userdata1 = self;
    desc.uncapturedErrorCallbackInfo.callback = Engine::onUncapturedError;
    desc.uncapturedErrorCallbackInfo.userdata1 = self;

    WGPURequestDeviceCallbackInfo ci = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
    ci.mode = WGPUCallbackMode_AllowSpontaneous;
    ci.callback = Engine::onDevice;
    ci.userdata1 = self;
    wgpuAdapterRequestDevice(adapter, &desc, ci);
}

void Engine::onDevice(WGPURequestDeviceStatus status, WGPUDevice device,
                      WGPUStringView message, void* userdata1, void*) {
    Engine* self = static_cast<Engine*>(userdata1);
    if (!self) return;
    if (status != WGPURequestDeviceStatus_Success || !device) {
        self->error("Could not create a WebGPU device: " + toStr(message));
        return;
    }
    self->device_ = device;
    self->createDevice();
}

void Engine::onDeviceLost(WGPUDevice const*, WGPUDeviceLostReason reason,
                          WGPUStringView message, void* userdata1, void*) {
    Engine* self = static_cast<Engine*>(userdata1);
    if (!self) return;
    if (reason == WGPUDeviceLostReason_Destroyed) return;
    self->deviceLost_ = true;
    self->running_ = false;
    const std::string msg = message.data ? toStr(message) : "The GPU device was lost.";
    std::printf("[Pookoo] device lost: %s\n", msg.c_str());
    if (self->callbacks_.onDeviceLost) self->callbacks_.onDeviceLost(msg);
}

void Engine::onUncapturedError(WGPUDevice const*, WGPUErrorType type, WGPUStringView message,
                               void* userdata1, void*) {
    Engine* self = static_cast<Engine*>(userdata1);
    const char* kind = "error";
    if (type == WGPUErrorType_Validation) kind = "validation";
    else if (type == WGPUErrorType_OutOfMemory) kind = "out-of-memory";
    else if (type == WGPUErrorType_Internal) kind = "internal";
    std::printf("[Pookoo] uncaptured %s: %s\n", kind, toStr(message).c_str());
    (void)self;
}

void Engine::configureSurface(int width, int height) {
    WGPUSurfaceConfiguration cfg = WGPU_SURFACE_CONFIGURATION_INIT;
    cfg.device = device_;
    cfg.format = format_;
    cfg.usage = WGPUTextureUsage_RenderAttachment;
    cfg.width = uint32_t(width);
    cfg.height = uint32_t(height);
    cfg.alphaMode = WGPUCompositeAlphaMode_Auto;
    cfg.presentMode = WGPUPresentMode_Fifo;
    wgpuSurfaceConfigure(surface_, &cfg);
}

void Engine::createDevice() {
    if (!device_) return;
    renderer_ = std::make_unique<Renderer>(device_, surface_, format_, quality_.shadow);
    const bool ok = renderer_->init([this](const char* stage) {
        if (callbacks_.onStage) callbacks_.onStage(stage);
    });
    if (!ok) {
        error("WebGPU initialization failed. Check the browser console for details.");
        return;
    }
    applySize();
    emscripten_set_resize_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, true, Engine::onWindowResize);
    ready_ = true;
    if (onReady_) onReady_();
}

bool Engine::onWindowResize(int, const EmscriptenUiEvent*, void* userdata) {
    Engine* self = static_cast<Engine*>(userdata);
    if (self) self->queueResize();
    return true;
}

void Engine::queueResize() { resizeQueued_ = true; }

void Engine::applySize() {
    if (!renderer_ || !renderer_->ready()) return;
    double cssW = 0.0, cssH = 0.0;
    if (emscripten_get_element_css_size(canvasSelector_.c_str(), &cssW, &cssH) != EMSCRIPTEN_RESULT_SUCCESS ||
        cssW < 2.0 || cssH < 2.0) {
        cssW = 1280.0;
        cssH = 720.0;
    }
    const double dprRaw = EM_ASM_DOUBLE({ return (typeof window !== 'undefined' && window.devicePixelRatio) || 1; });
    // The canvas, swap chain, composite and engine HUD run at the display's
    // actual pixel density. This is what keeps text crisp on HiDPI/Retina
    // screens; an engine UI layer must not be an upscaled low-DPI bitmap.
    // Cap the output only for extreme displays, not for quality tiers.
    const double maxOutputPixels = 16000000.0;
    int outW = std::max(2, int(std::lround(cssW * dprRaw)));
    int outH = std::max(2, int(std::lround(cssH * dprRaw)));
    const double outScale = std::min({
        1.0,
        std::sqrt(maxOutputPixels / (double(outW) * double(outH))),
        8192.0 / double(std::max(outW, outH)),
    });
    outW = std::max(2, int(std::lround(outW * outScale)));
    outH = std::max(2, int(std::lround(outH * outScale)));

    // Quality presets still control the 3D scene render target exactly as
    // before. Compute that target from the clamped quality DPR and pixel
    // budget, independently of the native-resolution display surface.
    const double sceneDpr = std::min(dprRaw, double(quality_.maxDpr));
    const int sceneOutW = std::max(2, int(std::lround(cssW * sceneDpr)));
    const int sceneOutH = std::max(2, int(std::lround(cssH * sceneDpr)));
    const double sceneScale = std::min(1.0, std::sqrt(double(quality_.maxPixels) /
        (double(sceneOutW) * double(sceneOutH))));
    const int sceneW = std::max(2, int(std::lround(sceneOutW * sceneScale)));
    const int sceneH = std::max(2, int(std::lround(sceneOutH * sceneScale)));

    int renderW = std::max(2, int(std::lround(sceneW * quality_.scale)));
    int renderH = std::max(2, int(std::lround(sceneH * quality_.scale)));
    const double renderScale = std::min(1.0, std::sqrt(double(quality_.maxRenderPixels) / (double(renderW) * double(renderH))));
    renderW = std::max(2, int(std::lround(renderW * renderScale)));
    renderH = std::max(2, int(std::lround(renderH * renderScale)));

    emscripten_set_canvas_element_size(canvasSelector_.c_str(), outW, outH);
    configureSurface(outW, outH);
    renderer_->resize(renderW, renderH, outW, outH);
    size_.outputWidth = outW;
    size_.outputHeight = outH;
    size_.renderWidth = renderW;
    size_.renderHeight = renderH;
    // Effective output density after the safety cap. The game derives its CSS
    // layout size from outputWidth/outputHeight divided by this value.
    size_.dpr = float(double(outW) / cssW);
}

void Engine::setScene(Scene* scene) {
    if (!renderer_ || !renderer_->ready()) return;
    if (!scene) return;
    renderer_->setScene(scene);
    scene_ = scene;
}

void Engine::start() {
    if (running_ || deviceLost_ || !ready_) return;
    running_ = true;
    lastTime_ = nowMs();
    fpsWindowStart_ = lastTime_;
    fpsFrames_ = 0;
    emscripten_set_main_loop_arg(Engine::frameThunk, this, 0, 0);
    if (!renderingEnabled_) startBackgroundTimer();
}

void Engine::stop() {
    if (!running_) return;
    running_ = false;
    stopBackgroundTimer();
    emscripten_cancel_main_loop();
}

void Engine::setPaused(bool paused) {
    paused_ = paused;
    lastTime_ = nowMs();
    lastBackgroundTime_ = lastTime_;
}

void Engine::setRenderingEnabled(bool enabled) {
    if (renderingEnabled_ == enabled) return;
    renderingEnabled_ = enabled;
    if (enabled) {
        stopBackgroundTimer();
        lastTime_ = nowMs();
        fpsWindowStart_ = lastTime_;
        fpsFrames_ = 0;
    } else if (running_) {
        startBackgroundTimer();
    }
}

void Engine::startBackgroundTimer() {
    if (backgroundTimerId_ >= 0) return;
    lastBackgroundTime_ = nowMs();
    backgroundTimerId_ = emscripten_set_interval(Engine::backgroundThunk, 16.0, this);
}

void Engine::stopBackgroundTimer() {
    if (backgroundTimerId_ < 0) return;
    emscripten_clear_interval(backgroundTimerId_);
    backgroundTimerId_ = -1;
}

void Engine::backgroundThunk(void* userData) {
    Engine* self = static_cast<Engine*>(userData);
    if (self) self->backgroundTick();
}

void Engine::backgroundTick() {
    if (!running_ || renderingEnabled_) return;
    const double t = nowMs();
    double elapsed = (t - lastBackgroundTime_) * 0.001;
    lastBackgroundTime_ = t;
    if (!std::isfinite(elapsed) || elapsed <= 0.0) return;
    elapsed = std::min(elapsed, 2.0);

    Scene* s = scene_;
    if (s) {
        float remaining = float(elapsed);
        while (remaining > 1e-5f) {
            const float dt = std::min(remaining, 0.1f);
            if (!paused_) {
                s->time += dt * timeScale_;
                if (s->onUpdate) s->onUpdate(dt, s->time);
            }
            remaining -= dt;
        }
    }
    if (callbacks_.onFrame) callbacks_.onFrame(float(elapsed), *this);
}

void Engine::setTimeScale(float scale) { timeScale_ = std::max(0.01f, std::min(4.0f, scale)); }

void Engine::setQuality(const std::string& name) {
    const QualityPreset* p = qualityPreset(name);
    if (!p) return;
    qualityName_ = name;
    quality_ = *p;
    if (renderer_) renderer_->setShadowMapSize(p->shadow);
    applySize();
}

void Engine::frameThunk(void* userData) {
    Engine* self = static_cast<Engine*>(userData);
    if (self) self->tick();
}

void Engine::tick() {
    if (!running_) return;
    if (!renderingEnabled_) return;
    if (resizeQueued_) {
        resizeQueued_ = false;
        applySize();
    }
    const double t = nowMs();
    float dt = float((t - lastTime_) * 0.001);
    lastTime_ = t;
    if (!std::isfinite(dt) || dt <= 0.0f) dt = 1.0f / 60.0f;
    dt = std::min(dt, 0.1f);
    Scene* s = scene_;
    if (s) {
        if (!paused_) {
            s->time += dt * timeScale_;
            if (s->onUpdate) s->onUpdate(dt, s->time);
        }
        if (callbacks_.onBeforeRender) callbacks_.onBeforeRender(dt, *this);
        if (renderer_) renderer_->render(s);
    }
    fpsFrames_++;
    const double elapsed = (t - fpsWindowStart_) * 0.001;
    if (elapsed >= 0.5) {
        const float fps = float(fpsFrames_) / float(elapsed);
        telemetry_.fps = fps;
        telemetry_.frameMs = 1000.0f / std::max(fps, 0.001f);
        fpsFrames_ = 0;
        fpsWindowStart_ = t;
        telemetry_.frames++;
    }
    if (callbacks_.onFrame) callbacks_.onFrame(dt, *this);
}

void Engine::frame(float dt) { (void)dt; tick(); }

} // namespace pookoo
