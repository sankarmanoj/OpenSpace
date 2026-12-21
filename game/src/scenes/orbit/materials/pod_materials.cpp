// Long Ascent — materials for the Rocket Pod in Orbit scene.
#include "pod_materials.hpp"

#include "../textures/pod_textures.hpp"

namespace game::orbit {

using namespace pookoo;

PodMaterials buildPodMaterials() {
    PodMaterials m;
    m.ceramic = material("orbit-ceramic")
        .color("#e2dccf").roughness(0.38f).metallic(0.04f).clearcoat(0.42f).clearcoatRoughness(0.18f)
        .detail(0.22f, 2.1f).build();
    m.module = material("orbit-service-white")
        .color("#c2c6c8").roughness(0.46f).metallic(0.16f).clearcoat(0.26f).clearcoatRoughness(0.24f)
        .detail(0.30f, 1.7f).build();
    m.metal = material("orbit-machined-metal")
        .color("#8b929c").roughness(0.33f).metallic(0.90f).clearcoat(0.15f)
        .detail(0.14f, 4.0f).build();
    m.dark = material("orbit-graphite")
        .color("#1c2128").roughness(0.41f).metallic(0.72f).detail(0.12f, 6.0f).build();
    m.frame = material("orbit-window-frame")
        .color("#59636f").roughness(0.38f).metallic(0.66f).clearcoat(0.25f).clearcoatRoughness(0.2f).build();
    m.glass = material("orbit-window-glass")
        .color("#07111c").roughness(0.05f).metallic(0.38f).clearcoat(0.94f).clearcoatRoughness(0.035f)
        .emissive("#6f9bd8").emissiveIntensity(0.07f).build();
    m.gold = material("orbit-gold-foil")
        .color("#ffffff").roughness(0.41f).metallic(0.42f).clearcoat(0.14f).detail(0.62f, 5.0f)
        .baseColor(goldFoilTexture()).build();
    m.solar = material("orbit-solar-panel")
        .color("#ffffff").roughness(0.23f).metallic(0.42f).clearcoat(0.62f).clearcoatRoughness(0.04f)
        .baseColor(solarTexture()).build();
    m.orange = material("orbit-signal-orange")
        .color("#d85a21").roughness(0.44f).metallic(0.08f).clearcoat(0.30f).detail(0.18f, 2.6f).build();
    m.nozzle = material("orbit-niobium-nozzle")
        .color("#605850").roughness(0.27f).metallic(1.0f).clearcoat(0.1f)
        .detail(0.18f, 5.0f).build();
    m.nozzleInner = material("orbit-nozzle-interior")
        .color("#24201d").roughness(0.42f).metallic(0.85f).build();
    m.beacon = material("orbit-strobe")
        .color("#2a0905").roughness(0.3f).metallic(0.0f)
        .emissive("#ff4a20").emissiveIntensity(3.0f).shadows(false, false).build();
    return m;
}

Material* podPlaqueMaterial(TextureAsset* tex, const std::string& name) {
    return material(name)
        .color("#ffffff").roughness(0.50f).metallic(0.06f).clearcoat(0.20f).clearcoatRoughness(0.24f)
        .shadows(false, true).baseColor(tex).lodBias(1.0f).build();
}

Material* podBadgeMaterial(TextureAsset* tex, const std::string& name) {
    return material(name)
        .color("#ffffff").roughness(0.50f).metallic(0.0f).clearcoat(0.12f)
        .side("double").shadows(false, true).baseColor(tex).alphaTest(0.45f).lodBias(1.4f).build();
}

} // namespace game::orbit
