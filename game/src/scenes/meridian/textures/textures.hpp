// Long Ascent — internal procedural texture helpers for the Meridian complex.
#pragma once

#include <string>

#include "pookoo/material.hpp"

namespace game {
namespace meridian {

/** A fitted, tracked alpha texture. Text fills the requested area without distortion. */
struct FitOpts {
    int width = 1024;
    int height = 384;
    std::string fill = "#0e1622";
    float fitW = 0.92f;
    float fitH = 0.82f;
    float tracking = 0.0f;
    int weight = 900;
    std::string family = "\"Helvetica Neue\", Helvetica, Arial, sans-serif";
    bool bleed = true;
    std::string stroke = "";
    float strokeWidth = 0.0f;
};

pookoo::TextureAsset* fittedText(const std::string& text, const FitOpts& opts = FitOpts{});

/** Build an emblem texture: orbit sigil + wordmark. */
struct WordmarkOpts {
    int width = 1024;
    int height = 384;
    std::string mark = "#e9e7e0";
    std::string accent = "#e2672e";
    std::string text = "LONG ASCENT";
};

pookoo::TextureAsset* wordmarkTexture(const WordmarkOpts& opts = WordmarkOpts{});

/** Alpha-tested grass/bush card assets ("green" or "dry"). */
pookoo::TextureAsset* grassCardTexture(const std::string& kind = "green");
pookoo::TextureAsset* bushCardTexture(const std::string& kind = "green");

/** Tileable ground-detail texture used by the terrain material. */
pookoo::TextureAsset* groundDetailTexture();

} // namespace meridian
} // namespace game
