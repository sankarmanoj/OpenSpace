// Long Ascent — navball HUD renderer (C++ port).
//
// Pixel-painted navball background, cached canvas and the orthographic
// body-fixed attitude indicator. Split out of flight.cpp.

#include "game/flight/navball.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace game {

namespace {

// JS Math.round for the non-negative colour/alpha channels used below.
int jsRound(float v) { return int(std::floor(v + 0.5f)); }

// ---------------------------------------------------------------------------
// Navball background (pixel-painted 160x160 disc, cached canvas)
// ---------------------------------------------------------------------------

constexpr int kNavBg = 160;
Canvas2D* g_navBgCanvas = nullptr;

void paintNavBackground(float ux, float uy, float uz) {
    if (!g_navBgCanvas) g_navBgCanvas = new Canvas2D(kNavBg, kNavBg);
    static std::vector<uint8_t> data;
    if (data.size() != size_t(kNavBg) * size_t(kNavBg) * 4) {
        data.assign(size_t(kNavBg) * size_t(kNavBg) * 4, 0);
    }
    const float half = kNavBg * 0.5f;
    const float p = 2.8f; // contrast around the horizon
    const float skyLow[3] = {122.0f, 172.0f, 218.0f};
    const float skyHigh[3] = {22.0f, 62.0f, 132.0f};
    const float groundLow[3] = {162.0f, 106.0f, 66.0f};
    const float groundHigh[3] = {62.0f, 40.0f, 30.0f};
    (void)p;

    for (int py = 0; py < kNavBg; py++) {
        const float sy = (float(py) + 0.5f - half) / half;
        for (int px = 0; px < kNavBg; px++) {
            const float sx = (float(px) + 0.5f - half) / half;
            const float r2 = sx * sx + sy * sy;
            const size_t o = (size_t(py) * kNavBg + px) * 4;
            if (r2 >= 1.0f) {
                data[o + 0] = 0;
                data[o + 1] = 0;
                data[o + 2] = 0;
                data[o + 3] = 0;
                continue;
            }
            const float z = std::sqrt(std::max(0.0f, 1.0f - r2));
            // Screen up is body +Z; screen y grows downward, so v = -sy.
            const float d = ux * sx + uz * (-sy) + uy * z;
            const float edge = smoothstepf(0.0f, 0.035f, std::fabs(d));
            float c0, c1, c2;
            if (d >= 0.0f) {
                const float t = smoothstepf(0.0f, 0.85f, d);
                c0 = std::floor(lerpf(skyLow[0], skyHigh[0], t) + 0.5f);
                c1 = std::floor(lerpf(skyLow[1], skyHigh[1], t) + 0.5f);
                c2 = std::floor(lerpf(skyLow[2], skyHigh[2], t) + 0.5f);
            } else {
                const float t = smoothstepf(0.0f, 0.85f, -d);
                c0 = std::floor(lerpf(groundLow[0], groundHigh[0], t) + 0.5f);
                c1 = std::floor(lerpf(groundLow[1], groundHigh[1], t) + 0.5f);
                c2 = std::floor(lerpf(groundLow[2], groundHigh[2], t) + 0.5f);
            }
            // Soft bevel toward the rim.
            const float rim = std::pow(r2, 5.0f) * 0.22f;
            data[o + 0] = uint8_t(clampf(float(jsRound(c0 * (1.0f - rim))), 0.0f, 255.0f));
            data[o + 1] = uint8_t(clampf(float(jsRound(c1 * (1.0f - rim))), 0.0f, 255.0f));
            data[o + 2] = uint8_t(clampf(float(jsRound(c2 * (1.0f - rim))), 0.0f, 255.0f));
            const float alpha = 255.0f * smoothstepf(1.0f, 0.965f, r2) * (0.65f + 0.35f * edge);
            data[o + 3] = uint8_t(clampf(float(jsRound(alpha)), 0.0f, 255.0f));
        }
    }
    g_navBgCanvas->putPixels(data, kNavBg, kNavBg, 0, 0);
}

} // namespace

// ---------------------------------------------------------------------------
// Navball / attitude indicator (orthographic, body-fixed view of the world)
// ---------------------------------------------------------------------------

void drawNavball(Canvas2D& canvas, const NavballState& state) {
    const int W = canvas.width();
    const int H = canvas.height();
    const float cx = float(W) * 0.5f;
    const float cy = float(H) * 0.5f;
    const float R = float(std::min(W, H)) * 0.445f;
    canvas.clearRect(0.0f, 0.0f, float(W), float(H));
    canvas.save();
    canvas.beginPath();
    canvas.arc(cx, cy, R, 0.0f, TAU);
    canvas.clip();

    const Quat q = state.q;
    const Vec3 bx = quatRotate(q, Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 by = quatRotate(q, Vec3{0.0f, 1.0f, 0.0f});
    const Vec3 bz = quatRotate(q, Vec3{0.0f, 0.0f, 1.0f});
    const float ux = bx.y;
    const float uy = by.y;
    const float uz = bz.y;

    // Always repaint: the horizon changes every attitude update.
    paintNavBackground(ux, uy, uz);
    canvas.setImageSmoothingEnabled(true);
    canvas.setImageSmoothingQuality("high");
    canvas.drawImage(*g_navBgCanvas, cx - R, cy - R, R * 2.0f, R * 2.0f);

    // Pitch ladder: constant world elevation circles.
    const Vec3 U{0.0f, 1.0f, 0.0f};
    const Vec3 E1{1.0f, 0.0f, 0.0f};
    const Vec3 E2{0.0f, 0.0f, -1.0f};
    auto addLine = [&](float elev, bool bold) {
        const float ce = std::cos(elev);
        const float se = std::sin(elev);
        bool started = false;
        canvas.beginPath();
        for (int i = 0; i <= 96; i++) {
            const float phi = (float(i) / 96.0f) * TAU;
            const float cp = std::cos(phi);
            const float sp = std::sin(phi);
            const Vec3 d{ce * (cp * E1.x + sp * E2.x) + se * U.x,
                         ce * (cp * E1.y + sp * E2.y) + se * U.y,
                         ce * (cp * E1.z + sp * E2.z) + se * U.z};
            const float zf = v3Dot(d, by);
            if (zf < 0.035f) {
                started = false;
                continue;
            }
            const float sx = v3Dot(d, bx) * R;
            const float sy = -v3Dot(d, bz) * R;
            const float px = cx + sx;
            const float py = cy + sy;
            if (px * sx + py * sy < -R * R) {
                started = false;
                continue;
            }
            if (!started) {
                canvas.moveTo(px, py);
                started = true;
            } else {
                canvas.lineTo(px, py);
            }
        }
        canvas.setStrokeStyle(bold ? "rgba(255,247,232,0.9)" : "rgba(255,247,232,0.34)");
        canvas.setLineWidth(bold ? 2.2f : 1.15f);
        canvas.stroke();
    };
    for (int deg = -75; deg <= 75; deg += 15) addLine(float(deg) * PI / 180.0f, deg == 0);

    // Prograde marker (green circle with a small dot).
    float speed = state.speed != 0.0f ? state.speed : v3Len(state.velocity);
    const Vec3 vell = state.velocity;
    auto drawDirMarker = [&](const Vec3& dir, const std::string& color,
                             const std::string& label, bool ring) {
        const float zf = v3Dot(dir, by);
        if (zf < 0.04f) return;
        const float x = cx + v3Dot(dir, bx) * R;
        const float y = cy - v3Dot(dir, bz) * R;
        canvas.save();
        canvas.setStrokeStyle(color);
        canvas.setFillStyle(color);
        canvas.setLineWidth(2.2f);
        if (ring) {
            canvas.beginPath();
            canvas.arc(x, y, 9.0f, 0.0f, TAU);
            canvas.stroke();
            canvas.beginPath();
            canvas.arc(x, y, 2.8f, 0.0f, TAU);
            canvas.fill();
        } else {
            canvas.beginPath();
            canvas.arc(x, y, 5.0f, 0.0f, TAU);
            canvas.stroke();
        }
        if (!label.empty()) {
            canvas.setFont("700 12px \"SF Mono\", \"Roboto Mono\", monospace");
            canvas.setTextAlign("center");
            canvas.setTextBaseline("bottom");
            canvas.fillText(label, x, y - 14.0f);
        }
        canvas.restore();
    };
    if (speed > 20.0f && state.launched && !state.crashed) {
        const Vec3 d = v3Scale(vell, 1.0f / speed);
        drawDirMarker(d, "rgba(120,236,173,0.95)", "", true);
        drawDirMarker(v3Neg(d), "rgba(120,236,173,0.55)", "", false);
    }

    if (state.sasOn) {
        Vec3 target;
        bool hasTarget = false;
        if (state.sasMode == 1 && speed > 5.0f) {
            target = v3Scale(vell, 1.0f / speed);
            hasTarget = true;
        } else if (state.sasMode == 2 && speed > 5.0f) {
            target = v3Scale(vell, -1.0f / speed);
            hasTarget = true;
        } else if (state.sasMode == 3) {
            target = Vec3{0.0f, 1.0f, 0.0f};
            hasTarget = true;
        } else if (state.sasMode == 4) {
            target = Vec3{0.0f, -1.0f, 0.0f};
            hasTarget = true;
        }
        if (hasTarget) {
            const float zf = v3Dot(target, by);
            if (zf > 0.04f) {
                const float x = cx + v3Dot(target, bx) * R;
                const float y = cy - v3Dot(target, bz) * R;
                canvas.save();
                canvas.translate(x, y);
                canvas.rotate(PI / 4.0f);
                canvas.setStrokeStyle("#8fd6ff");
                canvas.setLineWidth(2.4f);
                canvas.beginPath();
                canvas.rect(-8.0f, -8.0f, 16.0f, 16.0f);
                canvas.stroke();
                canvas.restore();
            }
        }
    }
    canvas.restore();

    // Outer ring and the fixed aircraft reference symbol.
    canvas.save();
    canvas.setStrokeStyle("rgba(255,255,255,0.32)");
    canvas.setLineWidth(2.0f);
    canvas.beginPath();
    canvas.arc(cx, cy, R, 0.0f, TAU);
    canvas.stroke();
    canvas.setStrokeStyle("rgba(255,173,102,0.95)");
    canvas.setLineWidth(3.4f);
    canvas.setLineCap("round");
    canvas.beginPath();
    canvas.moveTo(cx - 57.0f, cy + 2.0f);
    canvas.lineTo(cx - 14.0f, cy + 2.0f);
    canvas.moveTo(cx + 57.0f, cy + 2.0f);
    canvas.lineTo(cx + 14.0f, cy + 2.0f);
    canvas.stroke();
    canvas.setFillStyle("rgba(255,173,102,0.95)");
    canvas.beginPath();
    canvas.arc(cx, cy + 2.0f, 4.2f, 0.0f, TAU);
    canvas.fill();
    canvas.restore();
}

} // namespace game
