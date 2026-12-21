// Long Ascent — Meridian material palette.
#include "game/scenes/meridian/materials/materials.hpp"

#include <string>

#include "pookoo/material.hpp"
#include "scenes/meridian/textures/textures.hpp"

namespace game {

using namespace pookoo;
using namespace meridian;

namespace {

Material* lampMaterial(const std::string& name, const std::string& hex, float intensity,
                       const std::string& colorHexValue = "#1a130c") {
    return material(name)
        .color(colorHexValue)
        .roughness(0.35f)
        .metallic(0.1f)
        .emissive(hex)
        .emissiveIntensity(intensity)
        .detail(0.1f, 8.0f)
        .build();
}

} // namespace

MeridianMaterials buildMeridianMaterials() {
    MeridianMaterials m;
    const LaunchPalette p = launchPalette();
    m.paintWhite = p.paintWhite;
    m.paintCream = p.paintCream;
    m.paintOrange = p.paintOrange;
    m.paintNavy = p.paintNavy;
    m.composite = p.composite;
    m.darkSteel = p.darkSteel;
    m.rawSteel = p.rawSteel;
    m.towerRed = p.towerRed;
    m.towerSteel = p.towerSteel;
    m.towerDark = p.towerDark;
    m.concreteWhite = p.concreteWhite;
    m.concrete = p.concrete;
    m.asphalt = p.asphalt;
    m.hazardYellow = p.hazardYellow;
    m.hazardBlack = p.hazardBlack;
    m.tankWhite = p.tankWhite;
    m.tankBlue = p.tankBlue;
    m.pipeInsulation = p.pipeInsulation;
    m.grass = p.grass;
    m.water = p.water;

    m.engineDark = material("engine-dark")
        .color("#25282b").roughness(0.5f).metallic(0.82f).detail(0.35f, 4.0f).build();
    m.flameHot = material("flame-hot")
        .shader("flame").color("#ffd38d").emissive("#ffc27a").emissiveIntensity(26.0f)
        .transparent(true).opacity(0.96f).shadows(false, false).side("double").build();
    m.flameOuter = material("flame-outer")
        .shader("flame").color("#ff8a36").emissive("#ff6a20").emissiveIntensity(8.5f)
        .transparent(true).opacity(0.38f).shadows(false, false).side("double").build();
    m.concretePad = material("pad-concrete")
        .color("#7f7b72").roughness(0.9f).metallic(0.0f).shader("pad").params(6.0f, 1.0f, 0.0f, 0.0f).build();
    m.padWalls = material("pad-walls")
        .color("#78746c").roughness(0.92f).metallic(0.0f).shader("pad").params(6.0f, 0.0f, 0.0f, 0.0f).build();
    m.apron = material("apron-concrete")
        .color("#56534c").roughness(0.94f).metallic(0.0f).shader("pad").params(5.0f, 0.0f, 0.0f, 0.0f).build();
    m.road = material("asphalt")
        .color("#242527").roughness(0.84f).metallic(0.0f).shader("pad").params(8.0f, 0.0f, 0.0f, 0.0f).build();
    m.lampWarm = lampMaterial("lamp-warm", "#ffc27a", 26.0f, "#1a120a");
    m.lampWhite = lampMaterial("lamp-white", "#e8f2ff", 18.0f, "#111418");
    m.lampRed = lampMaterial("lamp-red", "#ff3518", 14.0f, "#200604");
    m.hazard = m.hazardYellow;
    m.tankWhite2 = material("tank-white-2")
        .color("#c9c7bf").roughness(0.42f).metallic(0.06f).clearcoat(0.3f).detail(0.25f, 1.7f).build();
    m.tankBlue2 = material("tank-blue-2")
        .color("#275a7a").roughness(0.42f).metallic(0.1f).clearcoat(0.3f).detail(0.25f, 1.8f).build();
    m.tankOrange = material("tank-orange")
        .color("#d95e24").roughness(0.42f).metallic(0.08f).clearcoat(0.3f).detail(0.25f, 1.8f).build();
    m.buildingWhite = material("building-white")
        .color("#c8c5bc").roughness(0.74f).metallic(0.02f).detail(0.22f, 0.7f).build();
    m.buildingGray = material("building-gray")
        .color("#858a8d").roughness(0.7f).metallic(0.15f).detail(0.2f, 0.9f).build();
    m.roofGray = material("roof-gray")
        .color("#5c6469").roughness(0.6f).metallic(0.35f).detail(0.3f, 0.8f).build();
    m.glassDark = material("glass-dark")
        .color("#0f1a22").roughness(0.08f).metallic(0.65f).clearcoat(0.5f).clearcoatRoughness(0.05f).build();
    m.tire = material("tire").color("#0d0d0e").roughness(0.86f).metallic(0.0f).build();
    m.truckWhite = material("truck-white").color("#dbd9d0").roughness(0.45f).metallic(0.1f).clearcoat(0.25f).build();
    m.truckOrange = material("truck-orange").color("#d75a22").roughness(0.45f).metallic(0.1f).clearcoat(0.25f).build();
    m.truckSteel = material("truck-steel").color("#7b7d7c").roughness(0.5f).metallic(0.65f).build();
    m.darkTrim = material("dark-trim").color("#1b1d1f").roughness(0.6f).metallic(0.25f).build();
    m.fence = material("fence-steel").color("#6f7577").roughness(0.55f).metallic(0.7f).build();
    m.scrubDark = material("scrub-dark").color("#1f2614").roughness(0.96f).metallic(0.0f).build();
    m.scrubOlive = material("scrub-olive").color("#34361d").roughness(0.96f).metallic(0.0f).build();
    m.scrubDry = material("scrub-dry").color("#4a3f28").roughness(0.97f).metallic(0.0f).build();
    m.rockMat = material("coastal-rock").color("#3e3a34").roughness(0.94f).metallic(0.0f).build();
    m.coreOrange = material("core-foam-orange")
        .color("#c9581f").roughness(0.5f).metallic(0.02f).clearcoat(0.16f).clearcoatRoughness(0.35f)
        .detail(0.5f, 1.35f).build();
    m.coreSeam = material("core-foam-seam")
        .color("#a44315").roughness(0.56f).metallic(0.02f).clearcoat(0.1f).detail(0.35f, 2.4f).build();
    m.gantryGray = material("gantry-gray")
        .color("#8b9091").roughness(0.53f).metallic(0.33f).detail(0.42f, 2.6f).build();
    m.grassCardGreen = material("grass-card-green")
        .color("#ffffff").roughness(0.88f).metallic(0.0f).shader("foliage").side("double")
        .alphaTest(0.34f).lodBias(0.9f).detail(0.18f, 4.0f).baseColor(grassCardTexture("green")).build();
    m.grassCardDry = material("grass-card-dry")
        .color("#ffffff").roughness(0.9f).metallic(0.0f).shader("foliage").side("double")
        .alphaTest(0.34f).lodBias(0.9f).detail(0.18f, 4.0f).baseColor(grassCardTexture("dry")).build();
    m.bushCardGreen = material("bush-card-green")
        .color("#ffffff").roughness(0.92f).metallic(0.0f).shader("foliage").side("double")
        .alphaTest(0.32f).lodBias(0.8f).detail(0.2f, 3.0f).baseColor(bushCardTexture("green")).build();
    m.bushCardDry = material("bush-card-dry")
        .color("#ffffff").roughness(0.93f).metallic(0.0f).shader("foliage").side("double")
        .alphaTest(0.32f).lodBias(0.8f).detail(0.2f, 3.0f).baseColor(bushCardTexture("dry")).build();

    // Extra materials that only exist on the rocket/pad share names with the palette.
    m.engineBay = m.engineDark;
    m.nozzle = material("niobium-nozzle")
        .color("#4a403c").roughness(0.38f).metallic(0.92f).side("double").detail(0.45f, 8.0f).build();
    m.grass->textures[TextureBaseColor] = groundDetailTexture();
    return m;
}

} // namespace game
