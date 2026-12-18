// Pookoo C++ — WebGPU forward HDR renderer and frame graph.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include <webgpu/webgpu.h>

#include "pookoo/scene.hpp"

namespace pookoo {

class Renderer {
public:
    struct Stats {
        int draws = 0;
        int casters = 0;
        float triangles = 0.0f;
        int envBakes = 0;
    };

    Renderer(WGPUDevice device, WGPUSurface surface, WGPUTextureFormat format, uint32_t shadowSize = 4096);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /** Compiles shader modules and pipelines, creates immutable resources. */
    bool init(const std::function<void(const char*)>& onStage = {});

    /** Uploads scene resources and bakes the sky IBL. */
    void setScene(Scene* scene);

    /** Resize the internal render targets (render size) and the swap chain (output size). */
    void resize(int renderWidth, int renderHeight, int outputWidth, int outputHeight);

    void render(Scene* scene);

    void setShadowMapSize(uint32_t size);

    bool ready() const;
    uint32_t shadowSize() const;
    const Stats& stats() const;
    int renderWidth() const;
    int renderHeight() const;
    int outputWidth() const;
    int outputHeight() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pookoo
