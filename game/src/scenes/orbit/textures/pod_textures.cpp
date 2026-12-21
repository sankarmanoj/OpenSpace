// Long Ascent — procedural textures for the Rocket Pod in Orbit scene.
#include "pod_textures.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "pookoo/canvas2d.hpp"
#include "pookoo/math.hpp"

namespace game::orbit {

using namespace pookoo;

TextureAsset* plaqueTexture() {
    return canvasTexture(1024, 288, [](Canvas2D& ctx) {
        ctx.setFillStyle("#0a1017");
        ctx.fillRect(0, 0, 1024, 288);
        // Instrument-style frame: a cool outer rule, a thin inner rule and an
        // orange service stripe along the lower edge.
        ctx.setStrokeStyle("#4b586b");
        ctx.setLineWidth(9.0f);
        ctx.beginPath();
        ctx.rect(9.0f, 9.0f, 1006.0f, 270.0f);
        ctx.stroke();
        ctx.setStrokeStyle("rgba(210, 224, 242, 0.20)");
        ctx.setLineWidth(2.0f);
        ctx.beginPath();
        ctx.rect(26.0f, 26.0f, 972.0f, 236.0f);
        ctx.stroke();
        ctx.setFillStyle("#ff8a3c");
        ctx.fillRect(48.0f, 46.0f, 14.0f, 196.0f);
        ctx.fillRect(96.0f, 250.0f, 832.0f, 7.0f);

        ctx.setTextBaseline("middle");
        ctx.setTextAlign("left");
        ctx.setFillStyle("rgba(236, 241, 248, 0.66)");
        ctx.setFont("700 34px \"Helvetica Neue\", Helvetica, Arial, sans-serif");
        ctx.setLetterSpacing(8.0f);
        ctx.fillText("ROCKET POD", 98.0f, 60.0f);
        ctx.setLetterSpacing(0.0f);

        ctx.setFillStyle("#f3eee4");
        ctx.setFont("800 164px \"Helvetica Neue\", Helvetica, Arial, sans-serif");
        ctx.fillText("RP-01", 92.0f, 166.0f);
    }, true, true, "orbit-rp01-plaque");
}

TextureAsset* solarTexture() {
    return canvasTexture(512, 256, [](Canvas2D& ctx) {
        ctx.setFillStyle("#050b16");
        ctx.fillRect(0, 0, 512, 256);
        const int cols = 8, rows = 4;
        const float cw = 512.0f / float(cols), ch = 256.0f / float(rows);
        for (int r = 0; r < rows; r++) {
            for (int c = 0; c < cols; c++) {
                const float x = float(c) * cw + 3.0f;
                const float y = float(r) * ch + 3.0f;
                const float w = cw - 6.0f, h = ch - 6.0f;
                const float f = (float(r) * 0.17f + float(c) * 0.11f);
                const int rr = int(12 + 14 * f), gg = int(38 + 24 * f), bb = int(84 + 42 * f);
                CanvasGradient g = ctx.createLinearGradient(x, y, x + w, y + h);
                g.addColorStop(0.0f, "rgb(" + std::to_string(rr + 12) + "," + std::to_string(gg + 10) + "," + std::to_string(bb + 14) + ")");
                g.addColorStop(0.55f, "rgb(" + std::to_string(rr) + "," + std::to_string(gg) + "," + std::to_string(bb) + ")");
                g.addColorStop(1.0f, "rgb(" + std::to_string(std::max(2, rr - 8)) + "," + std::to_string(std::max(8, gg - 10)) + "," + std::to_string(std::max(20, bb - 22)) + ")");
                ctx.setFillStyle(g);
                ctx.fillRect(x, y, w, h);
                // Two hair-thin busbars per cell.
                ctx.setFillStyle("rgba(178, 200, 226, 0.30)");
                ctx.fillRect(x + w * 0.31f, y + 2.0f, 1.4f, h - 4.0f);
                ctx.fillRect(x + w * 0.64f, y + 2.0f, 1.4f, h - 4.0f);
                ctx.setFillStyle("rgba(7, 14, 28, 0.55)");
                ctx.fillRect(x, y + h * 0.5f - 0.8f, w, 1.6f);
            }
        }
    }, true, true, "orbit-solar-panel");
}

TextureAsset* goldFoilTexture() {
    return canvasTexture(512, 512, [](Canvas2D& ctx) {
        ctx.setFillStyle("#a9782d");
        ctx.fillRect(0, 0, 512, 512);
        const char* facets[] = {
            "rgba(255, 221, 142, 0.20)", "rgba(97, 61, 15, 0.25)",
            "rgba(226, 170, 70, 0.22)", "rgba(130, 84, 22, 0.20)",
            "rgba(247, 204, 113, 0.14)",
        };
        auto frac = [](float x) {
            x = std::fmod(x, 1.0f);
            return x < 0.0f ? x + 1.0f : x;
        };
        for (int i = 0; i < 78; i++) {
            const float x = frac(std::sin(float(i) * 12.9898f) * 43758.5453f) * 512.0f;
            const float y = frac(std::sin(float(i) * 78.233f + 1.7f) * 15371.1357f) * 512.0f;
            const float w = 44.0f + frac(std::sin(float(i) * 3.17f)) * 150.0f;
            const float h = 34.0f + frac(std::sin(float(i) * 9.11f + 2.0f)) * 100.0f;
            ctx.setFillStyle(facets[i % 5]);
            ctx.beginPath();
            ctx.moveTo(x, y);
            ctx.lineTo(x + w, y + h * 0.16f);
            ctx.lineTo(x + w * 0.80f, y + h);
            ctx.lineTo(x - w * 0.16f, y + h * 0.72f);
            ctx.closePath();
            ctx.fill();
        }
        ctx.setLineCap("round");
        for (int i = 0; i < 28; i++) {
            const float x = frac(std::sin(float(i) * 4.71f)) * 512.0f;
            const float y = frac(std::sin(float(i) * 6.43f + 0.9f)) * 512.0f;
            const float dx = frac(std::sin(float(i) * 2.33f)) * 90.0f - 45.0f;
            const float dy = frac(std::sin(float(i) * 5.59f)) * 120.0f - 60.0f;
            ctx.setStrokeStyle(i % 2 ? "rgba(255, 236, 184, 0.22)" : "rgba(64, 40, 8, 0.26)");
            ctx.setLineWidth(1.3f + float(i % 3) * 0.6f);
            ctx.beginPath();
            ctx.moveTo(x, y);
            ctx.lineTo(x + dx, y + dy);
            ctx.stroke();
        }
    }, true, true, "orbit-gold-foil");
}

TextureAsset* emblemTexture() {
    return canvasTexture(256, 256, [](Canvas2D& ctx) {
        ctx.clearRect(0, 0, 256, 256);
        ctx.setLineWidth(11.0f);
        ctx.setStrokeStyle("#ff9a4d");
        ctx.beginPath();
        ctx.arc(128.0f, 128.0f, 96.0f, 0.0f, TAU);
        ctx.stroke();
        ctx.setLineWidth(4.0f);
        ctx.setStrokeStyle("rgba(24, 32, 42, 0.85)");
        ctx.beginPath();
        ctx.arc(128.0f, 128.0f, 82.0f, 0.0f, TAU);
        ctx.stroke();
        // A stylised pod and orbit swoosh.
        ctx.setFillStyle("#18202a");
        ctx.beginPath();
        ctx.ellipse(128.0f, 128.0f, 76.0f, 28.0f, -0.55f, 0.0f, TAU);
        ctx.stroke();
        ctx.beginPath();
        ctx.moveTo(128.0f, 66.0f);
        ctx.lineTo(148.0f, 112.0f);
        ctx.lineTo(148.0f, 162.0f);
        ctx.lineTo(108.0f, 162.0f);
        ctx.lineTo(108.0f, 112.0f);
        ctx.closePath();
        ctx.fill();
        ctx.setFillStyle("#ff9a4d");
        ctx.beginPath();
        ctx.moveTo(128.0f, 42.0f);
        ctx.lineTo(146.0f, 80.0f);
        ctx.lineTo(110.0f, 80.0f);
        ctx.closePath();
        ctx.fill();
    }, true, true, "orbit-rp01-emblem");
}

} // namespace game::orbit
