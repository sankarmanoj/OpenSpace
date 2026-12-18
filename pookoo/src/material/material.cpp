#include "pookoo/material.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pookoo {

// ---------------------------------------------------------------------------
// Material builder
// ---------------------------------------------------------------------------

MaterialBuilder::MaterialBuilder(const std::string& name) { material_.name = name; }
MaterialBuilder& MaterialBuilder::shader(const std::string& s) { material_.shader = s; return *this; }
MaterialBuilder& MaterialBuilder::color(const std::string& hex) { material_.color = colorHex(hex); return *this; }
MaterialBuilder& MaterialBuilder::colorVec(const Vec3& c) { material_.color = c; return *this; }
MaterialBuilder& MaterialBuilder::metallic(float v) { material_.metallic = v; return *this; }
MaterialBuilder& MaterialBuilder::roughness(float v) { material_.roughness = v; return *this; }
MaterialBuilder& MaterialBuilder::emissive(const std::string& hex) { material_.emissive = colorHex(hex); return *this; }
MaterialBuilder& MaterialBuilder::emissiveVec(const Vec3& c) { material_.emissive = c; return *this; }
MaterialBuilder& MaterialBuilder::emissiveIntensity(float v) { material_.emissiveIntensity = v; return *this; }
MaterialBuilder& MaterialBuilder::clearcoat(float v) { material_.clearcoat = v; return *this; }
MaterialBuilder& MaterialBuilder::clearcoatRoughness(float v) { material_.clearcoatRoughness = v; return *this; }
MaterialBuilder& MaterialBuilder::opacity(float v) { material_.opacity = v; return *this; }
MaterialBuilder& MaterialBuilder::transparent(bool v) { material_.transparent = v; return *this; }
MaterialBuilder& MaterialBuilder::detail(float strength, float scale) {
    material_.detailStrength = strength;
    material_.detailScale = scale;
    return *this;
}
MaterialBuilder& MaterialBuilder::side(const std::string& s) { material_.side = s; return *this; }
MaterialBuilder& MaterialBuilder::shadows(bool cast, bool receive) {
    material_.castShadow = cast;
    material_.receiveShadow = receive;
    return *this;
}
MaterialBuilder& MaterialBuilder::params(float a, float b, float c, float d) {
    material_.params = {a, b, c, d};
    return *this;
}
MaterialBuilder& MaterialBuilder::texture(TextureSlot slot, TextureAsset* asset) {
    material_.textures[size_t(slot)] = asset;
    return *this;
}
MaterialBuilder& MaterialBuilder::alphaTest(float v) { material_.alphaTest = v; return *this; }
MaterialBuilder& MaterialBuilder::lodBias(float v) { material_.lodBias = v; return *this; }
MaterialBuilder& MaterialBuilder::roughnessBias(float v) { material_.roughnessBias = v; return *this; }
MaterialBuilder& MaterialBuilder::tag(const std::string& t) { material_.tag = t; return *this; }

Material* MaterialBuilder::build() {
    Material* m = new Material(material_);
    if (m->opacity < 1.0f) m->transparent = true;
    return m;
}

// ---------------------------------------------------------------------------
// Texture assets
// ---------------------------------------------------------------------------

TextureAsset* makeTextureAsset(int width, int height, std::vector<uint8_t> pixels,
                               bool srgb, bool mipmaps, const std::string& label) {
    TextureAsset* a = new TextureAsset();
    a->width = width;
    a->height = height;
    a->pixels = std::move(pixels);
    a->srgb = srgb;
    a->mipmaps = mipmaps;
    a->label = label;
    return a;
}

TextureAsset* textureFromCanvas(Canvas2D& canvas, bool srgb, bool mipmaps, const std::string& label) {
    return makeTextureAsset(canvas.width(), canvas.height(), canvas.getPixels(), srgb, mipmaps, label);
}

TextureAsset* canvasTexture(int width, int height, const std::function<void(Canvas2D&)>& draw,
                            bool srgb, bool mipmaps, const std::string& label) {
    Canvas2D canvas(width, height);
    canvas.clearRect(0, 0, float(width), float(height));
    draw(canvas);
    return textureFromCanvas(canvas, srgb, mipmaps, label);
}

void bleedTexture(TextureAsset* asset, const std::string& hex) {
    if (!asset) return;
    const Vec3 c = colorHex(hex);
    const uint8_t r = uint8_t(std::round(255.0f * linearToSrgb(c.x)));
    const uint8_t g = uint8_t(std::round(255.0f * linearToSrgb(c.y)));
    const uint8_t b = uint8_t(std::round(255.0f * linearToSrgb(c.z)));
    auto& d = asset->pixels;
    for (size_t i = 0; i + 3 < d.size(); i += 4) {
        if (d[i + 3] == 0) { d[i] = r; d[i + 1] = g; d[i + 2] = b; }
    }
}

namespace {
void roundRectPath(Canvas2D& ctx, float x, float y, float w, float h, float r) {
    ctx.beginPath();
    ctx.moveTo(x + r, y);
    ctx.arcTo(x + w, y, x + w, y + h, r);
    ctx.arcTo(x + w, y + h, x, y + h, r);
    ctx.arcTo(x, y + h, x, y, r);
    ctx.arcTo(x, y, x + w, y, r);
    ctx.closePath();
}
} // namespace

TextureAsset* textDecal(const std::string& text, const TextDecalOptions& opts) {
    const int width = opts.width;
    const int height = opts.height;
    return canvasTexture(width, height, [&](Canvas2D& ctx) {
        ctx.setFont(opts.font);
        ctx.setLetterSpacing(opts.tracking);
        ctx.setTextBaseline("middle");
        ctx.setTextAlign(opts.align);
        ctx.setFillStyle(opts.fill);
        ctx.setStrokeStyle(opts.stroke.empty() ? opts.fill : opts.stroke);
        ctx.setLineWidth(opts.strokeWidth);
        ctx.setLineJoin("round");
        const float x = opts.align == "center" ? width / 2.0f : (opts.align == "right" ? width - opts.padding : opts.padding);
        const float y = opts.valign == "middle" ? height / 2.0f + 2.0f
                        : (opts.valign == "top" ? height * 0.42f : height * 0.58f);
        if (opts.tracking == 0.0f) {
            if (opts.strokeWidth > 0) ctx.strokeText(text, x, y);
            ctx.fillText(text, x, y);
        } else {
            ctx.setTextAlign("left");
            // Iterate UTF-8 codepoints; signage is ASCII, but keep it general.
            std::vector<std::string> chars;
            for (size_t i = 0; i < text.size();) {
                unsigned char c = static_cast<unsigned char>(text[i]);
                size_t len = c < 0x80 ? 1 : (c < 0xE0 ? 2 : (c < 0xF0 ? 3 : 4));
                len = std::min(len, text.size() - i);
                chars.push_back(text.substr(i, len));
                i += len;
            }
            std::vector<float> widths;
            float total = 0.0f;
            for (const auto& ch : chars) {
                const float w = ctx.measureTextWidth(ch);
                widths.push_back(w);
                total += w;
            }
            total += opts.tracking * float(chars.size() - 1);
            float cx = opts.align == "center" ? (width - total) / 2.0f
                       : (opts.align == "right" ? width - opts.padding - total : opts.padding);
            for (size_t i = 0; i < chars.size(); i++) {
                if (opts.strokeWidth > 0) ctx.strokeText(chars[i], cx, y);
                ctx.fillText(chars[i], cx, y);
                cx += widths[i] + opts.tracking;
            }
        }
    }, true, true, "text:" + text.substr(0, 18));
}

TextureAsset* placardTexture(const std::vector<PlacardLine>& lines, const PlacardOptions& opts) {
    const int width = opts.width;
    const int height = opts.height;
    return canvasTexture(width, height, [&](Canvas2D& ctx) {
        if (!opts.bg.empty()) {
            ctx.setFillStyle(opts.bg);
            ctx.fillRect(0, 0, float(width), float(height));
        }
        const int n = int(lines.size());
        const float lineH = height / (float(n) + 0.6f);
        ctx.setTextAlign("center");
        ctx.setTextBaseline("middle");
        for (int i = 0; i < n; i++) {
            const auto& l = lines[i];
            ctx.setFont(l.font);
            ctx.setLetterSpacing(l.tracking);
            ctx.setFillStyle(l.fill);
            const float y = lineH * (float(i) + 0.8f);
            ctx.fillText(l.text, width / 2.0f, y);
        }
    }, true, true, opts.label);
}

TextureAsset* lightSignTexture(const std::string& text, const LightSignOptions& opts) {
    const int width = opts.width;
    const int height = opts.height;
    const std::string fg = opts.fill;
    return canvasTexture(width, height, [&](Canvas2D& ctx) {
        ctx.setFillStyle(opts.bg);
        ctx.fillRect(0, 0, float(width), float(height));
        ctx.setStrokeStyle(opts.border);
        const float lw = std::max(4.0f, height * 0.025f);
        ctx.setLineWidth(lw);
        roundRectPath(ctx, lw, lw, width - lw * 2, height - lw * 2, height * 0.05f);
        ctx.stroke();
        const std::string font = opts.font.empty()
            ? "800 " + std::to_string(int(std::round(height * 0.56f))) + "px \"SF Mono\", \"Roboto Mono\", Menlo, monospace"
            : opts.font;
        ctx.setFont(font);
        ctx.setLetterSpacing(opts.tracking);
        ctx.setFillStyle(fg);
        ctx.setTextAlign("center");
        ctx.setTextBaseline("middle");
        ctx.setShadowColor(fg);
        ctx.setShadowBlur(height * 0.12f);
        ctx.fillText(text, width / 2.0f, height / 2.0f + height * 0.02f);
    }, true, true, "sign:" + text);
}

TextureAsset* flagTexture(const FlagOptions& opts) {
    const int width = 512, height = 320;
    const std::string c1 = opts.c1, c2 = opts.c2, c3 = opts.c3;
    return canvasTexture(width, height, [&](Canvas2D& ctx) {
        ctx.setFillStyle(c1);
        ctx.fillRect(0, 0, float(width), float(height));
        ctx.setFillStyle(c2);
        ctx.fillRect(0, height * 0.64f, float(width), height * 0.2f);
        ctx.setFillStyle(c3);
        ctx.fillRect(0, height * 0.84f, float(width), height * 0.06f);
        ctx.setStrokeStyle(c3);
        ctx.setLineWidth(13.0f);
        ctx.beginPath();
        ctx.ellipse(width * 0.36f, height * 0.36f, 105, 39, -0.42f, 0, TAU);
        ctx.stroke();
        ctx.setFillStyle(c3);
        ctx.beginPath();
        ctx.arc(width * 0.36f, height * 0.36f, 25, 0, TAU);
        ctx.fill();
        ctx.setFillStyle(c2);
        ctx.beginPath();
        ctx.arc(width * 0.36f + 113, height * 0.36f - 48, 12, 0, TAU);
        ctx.fill();
        ctx.setFillStyle(c3);
        ctx.setTextBaseline("middle");
        ctx.setTextAlign("left");
        const std::string label = "LONG ASCENT";
        ctx.setFont("900 72px \"Helvetica Neue\", Arial, sans-serif");
        ctx.setLetterSpacing(8.0f);
        const float labelWidth = ctx.measureTextWidth(label);
        const float maxLabelWidth = width * 0.40f;
        if (labelWidth > maxLabelWidth) {
            const float fit = maxLabelWidth / labelWidth;
            ctx.setFont("900 " + std::to_string(std::max(22, int(std::floor(72 * fit)))) + "px \"Helvetica Neue\", Arial, sans-serif");
            ctx.setLetterSpacing(std::max(2.0f, float(std::round(8 * fit))));
        }
        ctx.fillText(label, width * 0.56f, height * 0.37f);
        ctx.setFont("700 25px \"Helvetica Neue\", Arial, sans-serif");
        ctx.setLetterSpacing(5.0f);
        ctx.setFillStyle("rgba(244,239,226,0.82)");
        ctx.fillText("MERIDIAN", width * 0.57f, height * 0.55f);
    }, true, true, "flag");
}

const DefaultTextureSet& defaultTextures() {
    static DefaultTextureSet set;
    static bool init = false;
    if (!init) {
        init = true;
        set.baseColor = makeTextureAsset(1, 1, {255, 255, 255, 255}, true, false, "default-white");
        set.normal = makeTextureAsset(1, 1, {128, 128, 255, 255}, false, false, "default-normal");
        set.orm = makeTextureAsset(1, 1, {255, 255, 255, 255}, false, false, "default-orm");
        set.emissive = makeTextureAsset(1, 1, {255, 255, 255, 255}, false, false, "default-emissive");
    }
    return set;
}

TextureAsset* particleNoiseTexture(int size) {
    Rng rng(0x51f15e);
    struct Channel { std::vector<int> grids; std::vector<float> weights; };
    const Channel channels[3] = {
        {{4, 8, 16, 32, 64}, {0.42f, 0.25f, 0.16f, 0.1f, 0.07f}},
        {{8, 16, 32, 64}, {0.42f, 0.28f, 0.18f, 0.12f}},
        {{2, 4, 8, 16}, {0.48f, 0.27f, 0.16f, 0.09f}},
    };
    struct Field { std::vector<float> field; float min = 0, max = 0; };
    std::vector<Field> fields;
    for (const auto& ch : channels) {
        std::vector<std::vector<float>> tables;
        for (int grid : ch.grids) {
            std::vector<float> table(size_t(grid) * size_t(grid));
            for (float& v : table) v = rng();
            tables.push_back(std::move(table));
        }
        Field f;
        f.field.resize(size_t(size) * size_t(size));
        f.min = 1e30f; f.max = -1e30f;
        for (int y = 0; y < size; y++) {
            for (int x = 0; x < size; x++) {
                float sum = 0.0f, wsum = 0.0f;
                for (size_t o = 0; o < ch.grids.size(); o++) {
                    const int grid = ch.grids[o];
                    const auto& table = tables[o];
                    const float fx = (float(x) / float(size)) * float(grid);
                    const float fy = (float(y) / float(size)) * float(grid);
                    const int ix = int(std::floor(fx)), iy = int(std::floor(fy));
                    float tx = fx - float(ix), ty = fy - float(iy);
                    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
                    const int x0 = ix % grid, x1 = (ix + 1) % grid, y0 = iy % grid, y1 = (iy + 1) % grid;
                    const float a = table[size_t(y0) * grid + x0], b = table[size_t(y0) * grid + x1];
                    const float c = table[size_t(y1) * grid + x0], d = table[size_t(y1) * grid + x1];
                    const float v = a + (b - a) * tx + (c - a) * ty + (a - b - c + d) * tx * ty;
                    sum += v * ch.weights[o];
                    wsum += ch.weights[o];
                }
                const float v = sum / wsum;
                f.field[size_t(y) * size + x] = v;
                if (v < f.min) f.min = v;
                if (v > f.max) f.max = v;
            }
        }
        fields.push_back(std::move(f));
    }
    std::vector<uint8_t> pixels(size_t(size) * size_t(size) * 4);
    for (size_t i = 0; i < size_t(size) * size_t(size); i++) {
        for (int c = 0; c < 3; c++) {
            const Field& f = fields[size_t(c)];
            const float t = clampf((f.field[i] - f.min) / (f.max - f.min), 0, 1);
            pixels[i * 4 + size_t(c)] = uint8_t(std::round(t * 255.0f));
        }
        pixels[i * 4 + 3] = 255;
    }
    return makeTextureAsset(size, size, std::move(pixels), false, true, "particle-noise");
}

LaunchPalette launchPalette() {
    LaunchPalette p;
    p.paintWhite = material("rocket-white").color("#d7d5ce").roughness(0.4f).metallic(0).clearcoat(0.45f).clearcoatRoughness(0.16f).detail(0.22f, 2.8f).build();
    p.paintCream = material("rocket-cream").color("#c7c2b5").roughness(0.48f).metallic(0).clearcoat(0.25f).detail(0.25f, 2.2f).build();
    p.paintOrange = material("rocket-orange").color("#d9481d").roughness(0.38f).metallic(0).clearcoat(0.5f).clearcoatRoughness(0.16f).detail(0.2f, 3.0f).build();
    p.paintNavy = material("rocket-navy").color("#101a2c").roughness(0.4f).metallic(0.05f).clearcoat(0.4f).detail(0.15f, 3.0f).build();
    p.composite = material("carbon-composite").color("#15171a").roughness(0.54f).metallic(0.12f).detail(0.35f, 7.0f).build();
    p.darkSteel = material("dark-steel").color("#3b3f44").roughness(0.48f).metallic(0.9f).detail(0.3f, 5.0f).build();
    p.rawSteel = material("raw-steel").color("#9a9b99").roughness(0.34f).metallic(0.92f).detail(0.35f, 6.0f).build();
    p.nozzle = material("niobium-nozzle").color("#4a403c").roughness(0.36f).metallic(0.92f).emissive("#1a0803").emissiveIntensity(0.2f).side("double").detail(0.4f, 8.0f).build();
    p.towerRed = material("tower-red").color("#9c3927").roughness(0.52f).metallic(0.35f).detail(0.36f, 3.4f).build();
    p.towerSteel = material("tower-steel").color("#7b7f80").roughness(0.46f).metallic(0.55f).detail(0.28f, 4.0f).build();
    p.towerDark = material("tower-dark").color("#2d3134").roughness(0.55f).metallic(0.55f).detail(0.2f, 5.5f).build();
    p.concreteWhite = material("concrete-white").color("#a6a39b").roughness(0.85f).metallic(0).shader("pad").params(0.48f, 0, 0, 0).build();
    p.concrete = material("concrete-apron").color("#807b70").roughness(0.9f).metallic(0).shader("pad").params(0.35f, 0, 0, 0).build();
    p.asphalt = material("asphalt").color("#2f3032").roughness(0.82f).metallic(0).shader("pad").params(0.72f, 0, 0, 0).build();
    p.hazardYellow = material("safety-yellow").color("#e3a51c").roughness(0.5f).metallic(0.1f).clearcoat(0.2f).detail(0.25f, 4.0f).build();
    p.hazardBlack = material("safety-black").color("#17181a").roughness(0.56f).metallic(0.1f).detail(0.2f, 4.0f).build();
    p.tankWhite = material("tank-white").color("#cac8c0").roughness(0.45f).metallic(0.05f).clearcoat(0.2f).detail(0.3f, 1.6f).build();
    p.tankBlue = material("tank-blue").color("#1e4d6d").roughness(0.48f).metallic(0.05f).clearcoat(0.2f).detail(0.25f, 1.8f).build();
    p.pipeInsulation = material("pipe-insulation").color("#b8b4a9").roughness(0.7f).metallic(0.25f).detail(0.5f, 3.0f).build();
    p.grass = material("coastal-scrub").color("#3b3a2a").roughness(0.95f).shader("terrain").build();
    p.water = material("lagoon-water").color("#0b2630").roughness(0.12f).shader("water").build();
    return p;
}

} // namespace pookoo
