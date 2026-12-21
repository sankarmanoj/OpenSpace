// Long Ascent — Meridian material palette shared by the scene and its objects.
#pragma once

namespace pookoo {
struct Material;
}

namespace game {

/**
 * Every material the Meridian launch complex is built from. The objects take a
 * reference to this palette and never own the materials themselves.
 */
struct MeridianMaterials {
    // launchPalette()
    pookoo::Material* paintWhite = nullptr;
    pookoo::Material* paintCream = nullptr;
    pookoo::Material* paintOrange = nullptr;
    pookoo::Material* paintNavy = nullptr;
    pookoo::Material* composite = nullptr;
    pookoo::Material* darkSteel = nullptr;
    pookoo::Material* rawSteel = nullptr;
    pookoo::Material* nozzle = nullptr;
    pookoo::Material* towerRed = nullptr;
    pookoo::Material* towerSteel = nullptr;
    pookoo::Material* towerDark = nullptr;
    pookoo::Material* concreteWhite = nullptr;
    pookoo::Material* concrete = nullptr;
    pookoo::Material* asphalt = nullptr;
    pookoo::Material* hazardYellow = nullptr;
    pookoo::Material* hazardBlack = nullptr;
    pookoo::Material* tankWhite = nullptr;
    pookoo::Material* tankBlue = nullptr;
    pookoo::Material* pipeInsulation = nullptr;
    pookoo::Material* grass = nullptr;
    pookoo::Material* water = nullptr;
    // Site and vehicle extras.
    pookoo::Material* engineDark = nullptr;
    pookoo::Material* engineBay = nullptr;
    pookoo::Material* flameHot = nullptr;
    pookoo::Material* flameOuter = nullptr;
    pookoo::Material* concretePad = nullptr;
    pookoo::Material* padWalls = nullptr;
    pookoo::Material* apron = nullptr;
    pookoo::Material* road = nullptr;
    pookoo::Material* lampWarm = nullptr;
    pookoo::Material* lampWhite = nullptr;
    pookoo::Material* lampRed = nullptr;
    pookoo::Material* hazard = nullptr;
    pookoo::Material* tankWhite2 = nullptr;
    pookoo::Material* tankBlue2 = nullptr;
    pookoo::Material* tankOrange = nullptr;
    pookoo::Material* buildingWhite = nullptr;
    pookoo::Material* buildingGray = nullptr;
    pookoo::Material* roofGray = nullptr;
    pookoo::Material* glassDark = nullptr;
    pookoo::Material* tire = nullptr;
    pookoo::Material* truckWhite = nullptr;
    pookoo::Material* truckOrange = nullptr;
    pookoo::Material* truckSteel = nullptr;
    pookoo::Material* darkTrim = nullptr;
    pookoo::Material* fence = nullptr;
    pookoo::Material* scrubDark = nullptr;
    pookoo::Material* scrubOlive = nullptr;
    pookoo::Material* scrubDry = nullptr;
    pookoo::Material* rockMat = nullptr;
    pookoo::Material* coreOrange = nullptr;
    pookoo::Material* coreSeam = nullptr;
    pookoo::Material* gantryGray = nullptr;
    pookoo::Material* grassCardGreen = nullptr;
    pookoo::Material* grassCardDry = nullptr;
    pookoo::Material* bushCardGreen = nullptr;
    pookoo::Material* bushCardDry = nullptr;
};

/** Builds the complete Meridian material palette (and the procedural card assets it needs). */
MeridianMaterials buildMeridianMaterials();

} // namespace game
