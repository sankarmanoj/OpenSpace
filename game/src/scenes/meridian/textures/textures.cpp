// Long Ascent — Meridian procedural texture helpers.
#include "scenes/meridian/textures/textures.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "pookoo/canvas2d.hpp"
#include "pookoo/material.hpp"

namespace game {
namespace meridian {

using namespace pookoo;

namespace {

std::vector<std::string> splitCodepoints(const std::string& text) {
    std::vector<std::string> out;
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        size_t len = c < 0x80 ? 1 : (c < 0xE0 ? 2 : (c < 0xF0 ? 3 : 4));
        len = std::min(len, text.size() - i);
        out.push_back(text.substr(i, len));
        i += len;
    }
    return out;
}

} // namespace

TextureAsset* fittedText(const std::string& text, const FitOpts& o) {
    // Render large on a scratch canvas, then scale to fit the destination.
    const int fontPx = 300;
    const std::string font = std::to_string(o.weight) + " " + std::to_string(fontPx) + "px " + o.family;

    Canvas2D measureCtx(8, 8);
    measureCtx.setFont(font);
    const std::vector<std::string> chars = splitCodepoints(text);
    std::vector<float> widths;
    float total = 0.0f;
    for (const auto& ch : chars) {
        const float w = measureCtx.measureTextWidth(ch);
        widths.push_back(w);
        total += w;
    }
    if (!chars.empty()) total += o.tracking * float(chars.size() - 1);

    Canvas2D probe(int(std::ceil(total + 120.0f)), 520);
    probe.setFont(font);
    probe.setFillStyle(o.fill);
    probe.setStrokeStyle(o.stroke.empty() ? o.fill : o.stroke);
    probe.setLineWidth(o.strokeWidth);
    probe.setLineJoin("round");
    probe.setTextBaseline("alphabetic");
    float x = 60.0f;
    for (size_t i = 0; i < chars.size(); i++) {
        if (o.strokeWidth > 0) probe.strokeText(chars[i], x, 380.0f);
        probe.fillText(chars[i], x, 380.0f);
        x += widths[i] + o.tracking;
    }

    TextureAsset* asset = canvasTexture(o.width, o.height, [&](Canvas2D& ctx) {
        const float targetW = o.width * o.fitW;
        const float targetH = o.height * o.fitH;
        // visible text extent: width `total`, cap height roughly 0.74 * fontPx.
        const float s = std::min(targetW / total, targetH / (fontPx * 0.75f));
        ctx.save();
        ctx.setImageSmoothingEnabled(true);
        ctx.setImageSmoothingQuality("high");
        ctx.translate(o.width / 2.0f, o.height / 2.0f);
        ctx.scale(s, s);
        ctx.drawImage(probe, -(total / 2.0f + 60.0f), -268.0f);
        ctx.restore();
    }, true, true, "decal:" + text.substr(0, 16));
    if (o.bleed) bleedTexture(asset, o.fill);
    return asset;
}

TextureAsset* wordmarkTexture(const WordmarkOpts& o) {
    const int width = o.width, height = o.height;
    const std::string font = "900 260px \"Helvetica Neue\", Helvetica, Arial, sans-serif";
    Canvas2D pctx(8, 8);
    pctx.setFont(font);
    pctx.setLetterSpacing(2.0f);
    const float tw = pctx.measureTextWidth(o.text);
    const float markSize = float(height) * 0.64f;
    const float gap = float(height) * 0.12f;
    const float total = markSize + gap + tw;
    const float scale = std::min((float(width) * 0.9f) / total, (float(height) * 0.72f) / markSize);
    const float ox = (float(width) - total * scale) / 2.0f;

    TextureAsset* asset = canvasTexture(width, height, [&](Canvas2D& ctx) {
        ctx.save();
        ctx.translate(ox, float(height) / 2.0f);
        ctx.scale(scale, scale);
        // sigil
        const float cx = markSize / 2.0f, cy = 0.0f, r = markSize * 0.38f;
        ctx.setStrokeStyle(o.mark);
        ctx.setLineWidth(markSize * 0.055f);
        ctx.beginPath();
        ctx.ellipse(cx, cy, r, r * 0.38f, -0.55f, 0.0f, TAU);
        ctx.stroke();
        ctx.beginPath();
        ctx.ellipse(cx, cy, r * 0.88f, r * 0.32f, 0.95f, 0.0f, TAU);
        ctx.setStrokeStyle(o.accent);
        ctx.setLineWidth(markSize * 0.035f);
        ctx.stroke();
        ctx.setFillStyle(o.mark);
        ctx.beginPath();
        ctx.arc(cx, cy, markSize * 0.085f, 0.0f, TAU);
        ctx.fill();
        ctx.setFillStyle(o.accent);
        ctx.beginPath();
        ctx.arc(cx + r * 0.88f, cy - r * 0.5f, markSize * 0.045f, 0.0f, TAU);
        ctx.fill();
        // wordmark
        ctx.setFillStyle(o.mark);
        ctx.setFont(font);
        ctx.setLetterSpacing(2.0f);
        ctx.setTextBaseline("middle");
        ctx.setTextAlign("left");
        ctx.fillText(o.text, markSize + gap, markSize * 0.04f);
        ctx.restore();
    }, true, true, "wordmark");
    bleedTexture(asset, o.mark);
    return asset;
}

TextureAsset* grassCardTexture(const std::string& kind) {
    const bool dry = kind == "dry";
    Rng rng(dry ? 0x51a7u : 0x51a8u);
    const char* basePal[3];
    const char* midPal[3];
    const char* tipPal[3];
    const char* seedPal[3];
    if (dry) {
        basePal[0] = "#38301e"; basePal[1] = "#473b24"; basePal[2] = "#57472c";
        midPal[0] = "#6c5b35"; midPal[1] = "#7e693d"; midPal[2] = "#8c7242";
        tipPal[0] = "#ad9562"; tipPal[1] = "#bea571"; tipPal[2] = "#c9ae7b";
        seedPal[0] = "#c3a96e"; seedPal[1] = "#b39559"; seedPal[2] = "#d0b37f";
    } else {
        basePal[0] = "#243219"; basePal[1] = "#2e3d1e"; basePal[2] = "#394826";
        midPal[0] = "#4c5c2c"; midPal[1] = "#586934"; midPal[2] = "#637238";
        tipPal[0] = "#8b9752"; tipPal[1] = "#9da35f"; tipPal[2] = "#afb070";
        seedPal[0] = "#a99a63"; seedPal[1] = "#b8a46d"; seedPal[2] = "#9f905c";
    }
    return canvasTexture(256, 256, [&](Canvas2D& ctx) {
        const float w = 256.0f, h = 256.0f;
        ctx.clearRect(0, 0, w, h);
        ctx.setLineCap("round");
        ctx.setLineJoin("round");
        const int count = dry ? 34 : 42;
        for (int i = 0; i < count; i++) {
            // Triangular cluster around the centre; roots are dense at the bottom.
            const float r1 = rng(), r2 = rng(), r3 = rng();
            const float bx = w * 0.5f + (r1 + r2 + r3 - 1.5f) * w * 0.32f;
            const float by = h - 2.0f;
            const float height = h * (0.26f + std::pow(rng(), 0.78f) * 0.70f);
            const float lean = (rng() - 0.5f) * w * 0.5f;
            const float tipX = clampf(bx + lean, 4.0f, w - 4.0f);
            const float tipY = by - height;
            const float bendX = bx + lean * 0.26f + (rng() - 0.5f) * w * 0.06f;
            const float bendY = by - height * 0.56f;
            const float width = (dry ? 1.0f : 1.25f) + rng() * 2.0f;
            const float pb = rng(), pm = rng(), pt = rng();
            const char* baseCol = basePal[int(pb * 3.0f) % 3];
            const char* midCol = midPal[int(pm * 3.0f) % 3];
            const char* tipCol = tipPal[int(pt * 3.0f) % 3];
            CanvasGradient grad = ctx.createLinearGradient(bx, by, tipX, tipY);
            grad.addColorStop(0.0f, baseCol);
            grad.addColorStop(0.52f, midCol);
            grad.addColorStop(1.0f, tipCol);
            ctx.setStrokeStyle(grad);
            ctx.setLineWidth(width);
            ctx.beginPath();
            ctx.moveTo(bx, by);
            ctx.quadraticCurveTo(bendX, bendY, tipX, tipY);
            ctx.stroke();

            // Pale seed heads on the taller stems.
            if (rng() < (dry ? 0.32f : 0.10f) && height > h * 0.5f) {
                const float angle = std::atan2(tipY - bendY, tipX - bendX) + PI * 0.5f;
                ctx.save();
                ctx.translate(tipX, tipY);
                ctx.rotate(angle);
                ctx.setFillStyle(seedPal[int(rng() * 3.0f) % 3]);
                for (int k = 0; k < 3; k++) {
                    ctx.beginPath();
                    ctx.ellipse(float(k) * 2.6f, 3.2f, 1.25f, 3.2f, 0.0f, 0.0f, TAU);
                    ctx.fill();
                }
                ctx.restore();
            }
        }
    }, true, true, "grass-card-" + kind);
}

TextureAsset* bushCardTexture(const std::string& kind) {
    const bool dry = kind == "dry";
    Rng rng(dry ? 0x7b22u : 0x7b23u);
    const char* greens[5];
    if (dry) {
        greens[0] = "#342c1c"; greens[1] = "#443722"; greens[2] = "#51422a"; greens[3] = "#5e4d31"; greens[4] = "#6c5937";
    } else {
        greens[0] = "#1d2814"; greens[1] = "#27351a"; greens[2] = "#334221"; greens[3] = "#405027"; greens[4] = "#50602f";
    }
    const char* seedCol = dry ? "#8f7a4d" : "#7d7547";
    return canvasTexture(256, 256, [&](Canvas2D& ctx) {
        const float w = 256.0f, h = 256.0f;
        ctx.clearRect(0, 0, w, h);
        ctx.setLineCap("round");
        const float cx = w * 0.5f, cy = h * 0.58f;
        const char* browns[3] = {"rgba(45,35,23,0.85)", "rgba(58,45,29,0.8)", "rgba(38,31,21,0.9)"};
        // Branch structure.
        for (int i = 0; i < 11; i++) {
            const float bx = cx + (rng() - 0.5f) * w * 0.18f;
            const float tx = cx + (rng() - 0.5f) * w * 0.72f;
            const float ty = h * (0.22f + rng() * 0.44f);
            const float mx = cx + (rng() - 0.5f) * w * 0.38f;
            ctx.setStrokeStyle(browns[i % 3]);
            ctx.setLineWidth(1.2f + rng() * 2.2f);
            ctx.beginPath();
            ctx.moveTo(bx, h - 2.0f);
            ctx.quadraticCurveTo(mx, h * 0.64f, tx, ty);
            ctx.stroke();
        }
        // Dense, irregular leaf clusters.
        for (int i = 0; i < 320; i++) {
            const float ang = rng() * TAU;
            const float rad = std::pow(rng(), 0.62f);
            const float px = cx + std::cos(ang) * rad * w * 0.43f;
            const float py = cy + std::sin(ang) * rad * h * 0.37f;
            const float size = 1.4f + rng() * 3.9f;
            const int shade = int(rng() * 5.0f) % 5;
            ctx.setFillStyle(greens[shade]);
            ctx.setGlobalAlpha(0.82f + rng() * 0.18f);
            const float rx = size * (0.55f + rng() * 0.4f);
            const float ry = size * (0.9f + rng() * 0.6f);
            const float rot = rng() * TAU;
            ctx.beginPath();
            ctx.ellipse(px, py, rx, ry, rot, 0.0f, TAU);
            ctx.fill();
        }
        // A few pale seed heads / dried twigs above the canopy.
        for (int i = 0; i < 16; i++) {
            ctx.setGlobalAlpha(0.85f);
            ctx.setStrokeStyle(seedCol);
            ctx.setLineWidth(1.1f);
            const float sx = cx + (rng() - 0.5f) * w * 0.72f;
            const float sy = h * (0.2f + rng() * 0.36f);
            ctx.beginPath();
            ctx.moveTo(sx, sy + 10.0f + rng() * 18.0f);
            ctx.lineTo(sx + (rng() - 0.5f) * 14.0f, sy);
            ctx.stroke();
        }
        ctx.setGlobalAlpha(1.0f);
    }, true, true, "bush-card-" + kind);
}

TextureAsset* groundDetailTexture() {
    Rng rng(0x5eedu);
    const int size = 512;
    return canvasTexture(size, size, [&](Canvas2D& ctx) {
        const float w = 512.0f, h = 512.0f;
        ctx.setFillStyle("#5b6435");
        ctx.fillRect(0, 0, w, h);
        // Broad tonal patches, wrapped around the edges for seamless tiling.
        const char* tones[6] = {"#525d2d", "#646f38", "#4b5628", "#767142", "#6d633d", "#5a6132"};
        for (int i = 0; i < 170; i++) {
            const float x = rng() * w, y = rng() * h;
            const float rx = 18.0f + rng() * 58.0f, ry = 12.0f + rng() * 38.0f;
            const float rot = rng() * TAU;
            const char* col = tones[int(rng() * 6.0f) % 6];
            ctx.setGlobalAlpha(0.06f + rng() * 0.09f);
            ctx.setFillStyle(col);
            for (float ox : {-w, 0.0f, w}) {
                for (float oy : {-h, 0.0f, h}) {
                    if (x + ox + rx < 0 || x + ox - rx > w || y + oy + ry < 0 || y + oy - ry > h) continue;
                    ctx.beginPath();
                    ctx.ellipse(x + ox, y + oy, rx, ry, rot, 0.0f, TAU);
                    ctx.fill();
                }
            }
        }
        // Closely packed blade strokes.
        const char* blades[8] = {"#33411f", "#3c4a23", "#465329", "#525f2e", "#626c37", "#747c3d", "#878348", "#7f7447"};
        ctx.setLineCap("round");
        for (int i = 0; i < 5600; i++) {
            const float x = rng() * w, y = rng() * h;
            const float len = 3.0f + std::pow(rng(), 0.8f) * 13.0f;
            const float lean = (rng() - 0.5f) * 11.0f;
            const char* col = blades[int(rng() * 8.0f) % 8];
            ctx.setStrokeStyle(col);
            ctx.setLineWidth(0.7f + rng() * 1.55f);
            ctx.setGlobalAlpha(0.34f + rng() * 0.55f);
            const bool lowX = x < 16.0f, highX = x > w - 16.0f;
            const bool lowY = y < 16.0f, highY = y > h - 16.0f;
            const float xs[2] = {0.0f, lowX ? w : -w};
            const float ys[2] = {0.0f, lowY ? h : -h};
            const int nx = (lowX || highX) ? 2 : 1;
            const int ny = (lowY || highY) ? 2 : 1;
            for (int ix = 0; ix < nx; ix++) {
                for (int iy = 0; iy < ny; iy++) {
                    const float ox = xs[ix], oy = ys[iy];
                    ctx.beginPath();
                    ctx.moveTo(x + ox, y + oy);
                    ctx.quadraticCurveTo(x + ox + lean * 0.25f, y + oy - len * 0.55f, x + ox + lean, y + oy - len);
                    ctx.stroke();
                }
            }
        }
        ctx.setGlobalAlpha(1.0f);
        // Occasional pale seed flecks.
        for (int i = 0; i < 420; i++) {
            ctx.setGlobalAlpha(0.18f + rng() * 0.22f);
            const bool light = rng() < 0.5f;
            ctx.setFillStyle(light ? "#c0ad78" : "#a59a6a");
            const float x = rng() * w, y = rng() * h;
            const float rad = 0.5f + rng() * 1.1f;
            ctx.beginPath();
            ctx.arc(x, y, rad, 0.0f, TAU);
            ctx.fill();
        }
        ctx.setGlobalAlpha(1.0f);
    }, true, true, "ground-detail-turf");
}

} // namespace meridian
} // namespace game
