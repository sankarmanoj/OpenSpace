// Pookoo C++ — materials and procedural texture assets.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "pookoo/canvas2d.hpp"
#include "pookoo/math.hpp"

namespace pookoo {

struct TextureAsset {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels; // RGBA8, top-left origin
    bool srgb = true;
    bool mipmaps = true;
    std::string label = "pookoo-texture";
};

enum TextureSlot {
    TextureBaseColor = 0,
    TextureNormal = 1,
    TextureORM = 2,
    TextureEmissive = 3,
};

struct Material {
    std::string name = "material";
    std::string shader = "pbr";
    Vec3 color{1, 1, 1};
    float metallic = 0.0f;
    float roughness = 0.5f;
    Vec3 emissive{0, 0, 0};
    float emissiveIntensity = 0.0f;
    float clearcoat = 0.0f;
    float clearcoatRoughness = 0.08f;
    float opacity = 1.0f;
    bool transparent = false;
    float detailStrength = 0.0f;
    float detailScale = 8.0f;
    std::string side = "front";
    bool castShadow = true;
    bool receiveShadow = true;
    std::array<float, 4> params{0, 0, 0, 0};
    std::array<TextureAsset*, 4> textures{nullptr, nullptr, nullptr, nullptr};
    float alphaTest = 0.0f;
    float lodBias = 0.0f;
    float roughnessBias = 0.0f;
    Vec2 uvScale{1, 1};
    std::string tag;
    bool operator==(const std::string& other) const { return name == other; }
};

/** Fluent constructor for materials. */
class MaterialBuilder {
public:
    explicit MaterialBuilder(const std::string& name = "material");
    MaterialBuilder& shader(const std::string& s);
    MaterialBuilder& color(const std::string& hex);
    MaterialBuilder& colorVec(const Vec3& c);
    MaterialBuilder& metallic(float v);
    MaterialBuilder& roughness(float v);
    MaterialBuilder& emissive(const std::string& hex);
    MaterialBuilder& emissiveVec(const Vec3& c);
    MaterialBuilder& emissiveIntensity(float v);
    MaterialBuilder& clearcoat(float v);
    MaterialBuilder& clearcoatRoughness(float v);
    MaterialBuilder& opacity(float v);
    MaterialBuilder& transparent(bool v = true);
    MaterialBuilder& detail(float strength, float scale);
    MaterialBuilder& side(const std::string& s);
    MaterialBuilder& shadows(bool cast, bool receive = true);
    MaterialBuilder& params(float a, float b = 0, float c = 0, float d = 0);
    MaterialBuilder& texture(TextureSlot slot, TextureAsset* asset);
    MaterialBuilder& baseColor(TextureAsset* asset) { return texture(TextureBaseColor, asset); }
    MaterialBuilder& normalMap(TextureAsset* asset) { return texture(TextureNormal, asset); }
    MaterialBuilder& ormMap(TextureAsset* asset) { return texture(TextureORM, asset); }
    MaterialBuilder& emissiveMap(TextureAsset* asset) { return texture(TextureEmissive, asset); }
    MaterialBuilder& alphaTest(float v);
    MaterialBuilder& lodBias(float v);
    MaterialBuilder& roughnessBias(float v);
    MaterialBuilder& tag(const std::string& t);
    Material* build();

private:
    Material material_;
};

inline MaterialBuilder material(const std::string& name = "material") { return MaterialBuilder(name); }
inline Material* newMaterial(const std::string& name = "material") { return material(name).build(); }

// ---------------------------------------------------------------------------
// Procedural texture assets
// ---------------------------------------------------------------------------

TextureAsset* makeTextureAsset(int width, int height, std::vector<uint8_t> pixels,
                               bool srgb = true, bool mipmaps = true,
                               const std::string& label = "pookoo-texture");

TextureAsset* textureFromCanvas(Canvas2D& canvas, bool srgb = true, bool mipmaps = true,
                                const std::string& label = "canvas-texture");

TextureAsset* canvasTexture(int width, int height, const std::function<void(Canvas2D&)>& draw,
                            bool srgb = true, bool mipmaps = true,
                            const std::string& label = "canvas-texture");

/** Blend a solid colour into fully transparent pixels so mip-mapped lettering has clean edges. */
void bleedTexture(TextureAsset* asset, const std::string& hex);

struct TextDecalOptions {
    std::string font = "900 150px \"Helvetica Neue\", Helvetica, Arial, sans-serif";
    std::string fill = "#ffffff";
    float padding = 24.0f;
    float tracking = 0.0f;
    int height = 256;
    int width = 1024;
    std::string align = "center";
    std::string stroke = "";
    float strokeWidth = 0.0f;
    std::string valign = "middle";
};

TextureAsset* textDecal(const std::string& text, const TextDecalOptions& opts = {});

struct PlacardLine {
    std::string text;
    std::string font = "800 96px \"Helvetica Neue\", Helvetica, Arial, sans-serif";
    std::string fill = "#ffffff";
    float tracking = 0.0f;
};

struct PlacardOptions {
    int width = 1024;
    int height = 512;
    std::string bg = "";
    std::string label = "placard";
};

TextureAsset* placardTexture(const std::vector<PlacardLine>& lines, const PlacardOptions& opts = {});

struct LightSignOptions {
    int width = 512;
    int height = 192;
    std::string fill = "#ffb46a";
    std::string bg = "#050403";
    std::string border = "rgba(255,190,120,0.25)";
    std::string font = "";
    float tracking = 8.0f;
};

TextureAsset* lightSignTexture(const std::string& text, const LightSignOptions& opts = {});

struct FlagOptions {
    std::string c1 = "#0d2140";
    std::string c2 = "#e8642f";
    std::string c3 = "#f4efe2";
};

TextureAsset* flagTexture(const FlagOptions& opts = {});

struct DefaultTextureSet {
    TextureAsset* baseColor = nullptr;
    TextureAsset* normal = nullptr;
    TextureAsset* orm = nullptr;
    TextureAsset* emissive = nullptr;
};

const DefaultTextureSet& defaultTextures();

/** Tileable multi-octave value-noise texture used by the soft particle shader. */
TextureAsset* particleNoiseTexture(int size = 256);

struct LaunchPalette {
    Material* paintWhite = nullptr;
    Material* paintCream = nullptr;
    Material* paintOrange = nullptr;
    Material* paintNavy = nullptr;
    Material* composite = nullptr;
    Material* darkSteel = nullptr;
    Material* rawSteel = nullptr;
    Material* nozzle = nullptr;
    Material* towerRed = nullptr;
    Material* towerSteel = nullptr;
    Material* towerDark = nullptr;
    Material* concreteWhite = nullptr;
    Material* concrete = nullptr;
    Material* asphalt = nullptr;
    Material* hazardYellow = nullptr;
    Material* hazardBlack = nullptr;
    Material* tankWhite = nullptr;
    Material* tankBlue = nullptr;
    Material* pipeInsulation = nullptr;
    Material* grass = nullptr;
    Material* water = nullptr;
};

LaunchPalette launchPalette();

} // namespace pookoo
