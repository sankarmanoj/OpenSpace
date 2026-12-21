// Long Ascent — Earth satellite-map textures for the orbit scene.
#include "earth_textures.hpp"

#include <utility>
#include <vector>

#include <emscripten/val.h>

#include "pookoo/canvas2d.hpp"
#include "pookoo/material.hpp"

namespace game::orbit {

using namespace pookoo;

TextureAsset* earthCanvasTexture(const char* key, bool srgb, const char* label) {
    const emscripten::val assets = emscripten::val::global("__earthAssets");
    if (assets.isUndefined() || assets.isNull()) return nullptr;
    const emscripten::val canvases = assets["canvases"];
    if (canvases.isUndefined() || canvases.isNull()) return nullptr;
    emscripten::val canvas = canvases[key];
    if (canvas.isUndefined() || canvas.isNull()) return nullptr;
    Canvas2D source(canvas);
    return textureFromCanvas(source, srgb, true, label);
}

TextureAsset* clearOrbitClouds(const TextureAsset* src) {
    if (!src || src->width <= 0 || src->height <= 0 || src->pixels.empty()) return nullptr;
    std::vector<uint8_t> pixels = src->pixels;
    const int W = src->width, H = src->height;
    for (int j = 0; j < H; j++) {
        for (int i = 0; i < W; i++) {
            const size_t o = (size_t(j) * size_t(W) + size_t(i)) * 4;
            pixels[o + 1] = 0;
        }
    }
    return makeTextureAsset(src->width, src->height, std::move(pixels), false, src->mipmaps,
                            "orbit-nerid-mask");
}

} // namespace game::orbit
