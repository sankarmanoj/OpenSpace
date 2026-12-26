// Pookoo C++ — engine lifecycle, quality management, sizing and the frame loop.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <webgpu/webgpu.h>

#include "pookoo/renderer.hpp"
#include "pookoo/scene.hpp"

struct EmscriptenUiEvent;

namespace pookoo {

struct QualityPreset {
    std::string name;
    std::string label;
    // Internal 3D scene scale, relative to the scene reference resolution.
    float scale = 1.0f;
    // Cap for the 3D scene reference DPR. The canvas, swap chain, composite and
    // engine UI always follow the display's pixel density instead.
    float maxDpr = 2.0f;
    // Reference cap for the 3D scene target, applied before scale.
    uint32_t maxPixels = 2400000;
    uint32_t shadow = 4096;
    // Hard cap for the final 3D render target in pixels.
    uint32_t maxRenderPixels = 2400000;
};

const std::vector<QualityPreset>& qualityPresets();
const QualityPreset* qualityPreset(const std::string& name);

struct EngineCallbacks {
    std::function<void(const char*)> onStage;
    std::function<void(const std::string&)> onDeviceLost;
    // Runs after the scene update and before the renderer samples the camera.
    std::function<void(float, class Engine&)> onBeforeRender;
    // Runs after the frame has been submitted.
    std::function<void(float, class Engine&)> onFrame;
};

class Engine {
public:
    struct Size {
        // Backing-store/swap-chain size: always the native display result (up to
        // the engine's output safety cap).
        int outputWidth = 2;
        int outputHeight = 2;
        // Internal 3D scene target, governed by the quality preset.
        int renderWidth = 2;
        int renderHeight = 2;
        // Effective backing-store pixels per CSS pixel (outputWidth / CSS width).
        float dpr = 1.0f;
    };
    struct Telemetry {
        float fps = 0.0f;
        float frameMs = 0.0f;
        int frames = 0;
    };

    Engine(const std::string& canvasSelector, const std::string& qualityName, EngineCallbacks callbacks);
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    /** Requests a WebGPU adapter and device, configures the canvas and compiles pipelines. */
    void init(std::function<void()> onReady, std::function<void(const std::string&)> onError);

    void setScene(Scene* scene);
    void start();
    void stop();
    void setPaused(bool paused);
    bool paused() const { return paused_; }
    // When rendering is disabled the frame loop stops drawing but a background
    // simulation pump keeps advancing the scene.
    void setRenderingEnabled(bool enabled);
    bool renderingEnabled() const { return renderingEnabled_; }
    void setTimeScale(float scale);
    void setQuality(const std::string& name);
    void applySize();
    void queueResize();

    bool ready() const { return ready_; }
    bool running() const { return running_; }
    bool deviceLost() const { return deviceLost_; }
    const std::string& qualityName() const { return qualityName_; }
    const QualityPreset& quality() const { return quality_; }
    const Size& size() const { return size_; }
    const Telemetry& telemetry() const { return telemetry_; }
    Renderer* renderer() const { return renderer_.get(); }
    Scene* scene() const { return scene_; }
    WGPUDevice device() const { return device_; }
    WGPUAdapter adapter() const { return adapter_; }
    WGPUInstance instance() const { return instance_; }
    WGPUSurface surface() const { return surface_; }
    WGPUTextureFormat format() const { return format_; }

private:
    void configureSurface(int width, int height);
    void createDevice();
    void finishInit();
    void error(const std::string& message);
    void frame(float dt);
    void tick();
    void startBackgroundTimer();
    void stopBackgroundTimer();
    void backgroundTick();
    static void frameThunk(void* userData);
    static void backgroundThunk(void* userData);
    static void onAdapter(WGPURequestAdapterStatus status, WGPUAdapter adapter,
                          WGPUStringView message, void* userdata1, void* userdata2);
    static void onDevice(WGPURequestDeviceStatus status, WGPUDevice device,
                         WGPUStringView message, void* userdata1, void* userdata2);
    static void onDeviceLost(WGPUDevice const* device, WGPUDeviceLostReason reason,
                             WGPUStringView message, void* userdata1, void* userdata2);
    static void onUncapturedError(WGPUDevice const* device, WGPUErrorType type,
                                  WGPUStringView message, void* userdata1, void* userdata2);
    static bool onWindowResize(int eventType, const EmscriptenUiEvent* event, void* userdata);

    std::string canvasSelector_;
    std::string qualityName_;
    QualityPreset quality_;
    EngineCallbacks callbacks_;
    std::function<void()> onReady_;
    std::function<void(const std::string&)> onError_;

    WGPUInstance instance_ = nullptr;
    WGPUSurface surface_ = nullptr;
    WGPUAdapter adapter_ = nullptr;
    WGPUDevice device_ = nullptr;
    WGPUTextureFormat format_ = WGPUTextureFormat_BGRA8Unorm;
    std::unique_ptr<Renderer> renderer_;
    Scene* scene_ = nullptr;

    bool ready_ = false;
    bool running_ = false;
    bool paused_ = false;
    bool renderingEnabled_ = true;
    bool deviceLost_ = false;
    bool frameScheduled_ = false;
    bool resizeQueued_ = false;
    float timeScale_ = 1.0f;
    Size size_;
    Telemetry telemetry_;
    double lastTime_ = 0.0;
    double lastBackgroundTime_ = 0.0;
    int backgroundTimerId_ = -1;
    double fpsWindowStart_ = 0.0;
    int fpsFrames_ = 0;
};

} // namespace pookoo
