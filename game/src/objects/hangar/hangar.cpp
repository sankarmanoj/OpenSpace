// Long Ascent — Meridian integration hangar and mission-control annex.
#include "game/objects/hangar/hangar.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "game/common/part_map.hpp"
#include "game/scenes/meridian/materials/materials.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"
#include "scenes/meridian/common.hpp"

namespace game {

using namespace pookoo;
using namespace meridian;

namespace {

Geometry vaultGeometry(float length, float radius, int segments = 24) {
    Geometry g;
    for (int i = 0; i <= 1; i++) {
        const float x = (float(i) - 0.5f) * length;
        for (int j = 0; j <= segments; j++) {
            const float phi = (float(j) / float(segments)) * PI;
            const float sy = std::sin(phi), cz = std::cos(phi);
            g.positions.insert(g.positions.end(), {x, radius * sy, radius * cz});
            g.normals.insert(g.normals.end(), {0.0f, sy, cz});
            g.uvs.insert(g.uvs.end(), {float(i), float(j) / float(segments)});
            g.tangents.insert(g.tangents.end(), {0.0f, -cz, sy, 1.0f});
        }
    }
    const uint32_t stride = uint32_t(segments + 1);
    for (int j = 0; j < segments; j++) {
        const uint32_t a = uint32_t(j), b = stride + uint32_t(j), c = uint32_t(j + 1), d = stride + uint32_t(j + 1);
        g.indices.insert(g.indices.end(), {a, b, c, b, d, c});
    }
    return g;
}

Geometry vaultCapGeometry(float radius, int segments = 24, float sign = 1.0f) {
    Geometry g;
    g.positions = {0, 0, 0};
    g.normals = {sign, 0, 0};
    g.uvs = {0.5f, 0.5f};
    g.tangents = {0, 0, sign, 1};
    for (int j = 0; j <= segments; j++) {
        const float phi = (float(j) / float(segments)) * PI;
        g.positions.insert(g.positions.end(), {0.0f, std::sin(phi) * radius, std::cos(phi) * radius});
        g.normals.insert(g.normals.end(), {sign, 0.0f, 0.0f});
        g.uvs.insert(g.uvs.end(), {0.5f + std::cos(phi) * 0.5f, 0.5f + std::sin(phi) * 0.5f});
        g.tangents.insert(g.tangents.end(), {0.0f, 0.0f, sign, 1.0f});
    }
    for (int j = 0; j < segments; j++) {
        if (sign > 0) g.indices.insert(g.indices.end(), {0, uint32_t(j + 2), uint32_t(j + 1)});
        else g.indices.insert(g.indices.end(), {0, uint32_t(j + 1), uint32_t(j + 2)});
    }
    return g;
}

void buildHangar(Node* parent, MeridianMaterials& m) {
    PartMap pm;
    const float L = 58.0f, D = 30.0f, WALL = 24.0f;
    const float cx = -88.0f, cz = -72.0f, baseY = 0.035f;
    const auto T = [](float x, float y, float z) { return m4Translation(x, y, z); };
    // Concrete aprons under the hall and annex.
    pm.get(m.apron).addBox(L + 5.0f, 0.8f, D + 5.0f, T(0.0f, -0.4f, 0.0f));
    pm.get(m.apron).addBox(31.0f, 0.8f, 24.0f, T(L / 2.0f + 14.0f, -0.4f, 6.0f));
    // Main hall.
    pm.get(m.buildingWhite).addBox(L, WALL, D, T(0.0f, WALL / 2.0f, 0.0f));
    pm.get(m.roofGray).add(vaultGeometry(L, D / 2.0f + 0.15f, 28), T(0.0f, WALL, 0.0f));
    pm.get(m.buildingWhite).add(vaultCapGeometry(D / 2.0f + 0.15f, 28, 1.0f), T(L / 2.0f, WALL, 0.0f));
    pm.get(m.buildingWhite).add(vaultCapGeometry(D / 2.0f + 0.15f, 28, -1.0f), T(-L / 2.0f, WALL, 0.0f));
    // Roof ribs.
    for (float x = -L / 2.0f + 4.0f; x < L / 2.0f; x += 6.0f) {
        pm.get(m.buildingGray).add(vaultGeometry(0.42f, D / 2.0f + 0.32f, 24), T(x, WALL, 0.0f));
    }
    // Giant sliding door.
    pm.get(m.buildingGray).addBox(21.0f, 19.2f, 0.4f, T(0.0f, 9.6f, D / 2.0f + 0.14f));
    for (int i = -3; i <= 3; i++) {
        pm.get(m.darkTrim).addBox(0.28f, 19.2f, 0.25f, T(float(i) * 3.0f, 9.6f, D / 2.0f + 0.36f));
    }
    pm.get(m.hazardYellow).addBox(21.2f, 0.85f, 0.5f, T(0.0f, 19.55f, D / 2.0f + 0.3f));
    pm.get(m.hazardYellow).addBox(21.2f, 0.55f, 0.5f, T(0.0f, 0.28f, D / 2.0f + 0.3f));
    // Strip windows on the front and side walls.
    pm.get(m.glassDark).addBox(9.0f, 2.8f, 0.18f, T(-21.5f, 15.5f, D / 2.0f + 0.1f));
    pm.get(m.glassDark).addBox(9.0f, 2.8f, 0.18f, T(21.5f, 15.5f, D / 2.0f + 0.1f));
    for (float s : {-1.0f, 1.0f}) {
        pm.get(m.glassDark).addBox(0.18f, 2.4f, 20.0f, T(s * (L / 2.0f + 0.06f), 16.2f, 0.0f));
        for (float z = -8.0f; z <= 8.0f; z += 4.0f) {
            pm.get(m.darkTrim).addBox(0.24f, 2.7f, 0.16f, T(s * (L / 2.0f + 0.1f), 16.2f, z));
        }
    }
    // Painted band, vent stacks and roof plant.
    pm.get(m.paintOrange).addBox(L + 0.2f, 1.1f, 0.24f, T(0.0f, 20.7f, D / 2.0f + 0.12f));
    pm.get(m.paintOrange).addBox(0.24f, 1.1f, D + 0.2f, T(-(L / 2.0f + 0.1f), 20.7f, 0.0f));
    pm.get(m.paintOrange).addBox(0.24f, 1.1f, D + 0.2f, T(L / 2.0f + 0.1f, 20.7f, 0.0f));
    for (float x : {-17.0f, -8.0f, 0.0f, 8.0f, 17.0f}) {
        pm.get(m.buildingGray).addBox(3.2f, 2.2f, 4.2f, T(x, WALL + D / 2.0f + 0.6f, 0.0f));
        pm.get(m.darkTrim).addCylinder(0.42f, 0.36f, 1.5f, 14, T(x + 1.0f, WALL + D / 2.0f + 2.3f, 0.8f));
    }
    // Wall lamps.
    for (float x : {-13.5f, 13.5f}) {
        pm.get(m.lampWarm).addBox(1.3f, 0.25f, 0.28f, T(x, 15.8f, D / 2.0f + 0.34f));
    }
    // Annex (mission control) attached on the +X side, set slightly forward.
    pm.get(m.buildingWhite).addBox(26.0f, 9.4f, 19.0f, T(L / 2.0f + 14.0f, 4.7f, 6.0f));
    pm.get(m.roofGray).addBox(26.8f, 0.55f, 19.8f, T(L / 2.0f + 14.0f, 9.65f, 6.0f));
    pm.get(m.glassDark).addBox(22.0f, 2.6f, 0.2f, T(L / 2.0f + 14.0f, 5.9f, 15.58f));
    pm.get(m.darkTrim).addBox(23.0f, 0.24f, 0.3f, T(L / 2.0f + 14.0f, 7.35f, 15.62f));
    for (float x = L / 2.0f + 5.0f; x <= L / 2.0f + 23.0f; x += 4.5f) {
        pm.get(m.darkTrim).addBox(0.2f, 2.7f, 0.25f, T(x, 5.9f, 15.66f));
    }
    // Antenna dishes and roof rails.
    struct Dish { float dx, dz, s; };
    for (const Dish& d : {Dish{-7.0f, 1.0f, 1.0f}, Dish{4.0f, -3.0f, 0.75f}}) {
        const float ax = L / 2.0f + 14.0f + d.dx, az = 6.0f + d.dz;
        pm.get(m.rawSteel).addCylinder(0.22f, 0.18f, 2.6f, 10, T(ax, 11.2f, az));
        pm.get(m.tankWhite2).add(latheGeometry({{0.24f, 0.0f}, {0.85f, 0.45f}, {1.2f, 0.75f}}, 24, false),
            m4Mul(m4Translation(ax, 12.8f, az), m4Mul(m4RotationX(-0.9f), m4RotationY(0.5f * d.s))));
        pm.get(m.darkTrim).addCylinder(0.06f, 0.06f, 1.2f, 8, m4Mul(m4Translation(ax, 12.7f, az), m4RotationX(-0.9f)));
    }
    for (float s : {-1.0f, 1.0f}) {
        pm.get(m.hazardYellow).addBeam({L / 2.0f + 2.0f, 10.35f, 6.0f + s * 9.2f},
                                       {L / 2.0f + 26.0f, 10.35f, 6.0f + s * 9.2f}, 0.12f, 0.12f);
        for (float x = L / 2.0f + 2.0f; x <= L / 2.0f + 26.0f; x += 4.0f) {
            pm.get(m.towerSteel).addBox(0.09f, 1.0f, 0.09f, T(x, 9.95f, 6.0f + s * 9.2f));
        }
    }

    const std::vector<Mesh*> meshes = pm.finish(parent, {cx, baseY, cz}, "hangar-");
    for (Mesh* mesh : meshes) mesh->rotation = {0.0f, 0.22f, 0.0f};

    // Facade graphics (local +Z face, rotated with the hall).
    TextDecalOptions logoOpts;
    logoOpts.width = 1600; logoOpts.height = 320;
    logoOpts.font = "900 190px \"Helvetica Neue\", Arial, sans-serif";
    logoOpts.fill = "#0e1826";
    TextureAsset* logo = textDecal("LONG ASCENT", logoOpts);
    bleedTexture(logo, "#0e1826");
    Mesh* logoMesh = new Mesh(new Geometry(quadGeometry({0.0f, 22.5f, 15.18f}, {14.0f, 0.0f, 0.0f}, {0.0f, 2.5f, 0.0f})),
        decalMaterial(logo, "hangar-logo"), "hangar-logo", false, true);
    logoMesh->position = {cx, baseY, cz};
    logoMesh->rotation = {0.0f, 0.22f, 0.0f};
    parent->add(logoMesh);

    TextDecalOptions subOpts;
    subOpts.width = 1400; subOpts.height = 140;
    subOpts.font = "700 86px \"Helvetica Neue\", Arial, sans-serif";
    subOpts.fill = "#1a2431";
    TextureAsset* sub = textDecal("MERIDIAN LAUNCH COMPLEX", subOpts);
    bleedTexture(sub, "#1a2431");
    Mesh* subMesh = new Mesh(new Geometry(quadGeometry({0.0f, 21.25f, 15.15f}, {8.6f, 0.0f, 0.0f}, {0.0f, 0.84f, 0.0f})),
        decalMaterial(sub, "hangar-sub"), "hangar-sub", false, true);
    subMesh->position = {cx, baseY, cz};
    subMesh->rotation = {0.0f, 0.22f, 0.0f};
    parent->add(subMesh);
    // Illuminated operations sign over the door.
    LightSignOptions opsOpts;
    opsOpts.width = 1024; opsOpts.height = 160; opsOpts.fill = "#ffb25c"; opsOpts.tracking = 3.0f;
    TextureAsset* ops = lightSignTexture("PAD 01 · GO FOR LAUNCH", opsOpts);
    Mesh* opsMesh = signBoard(ops, 0.0f, 20.7f, 15.42f, 12.5f, 1.05f, "hangar-ops-sign");
    opsMesh->position = {cx, baseY, cz};
    opsMesh->rotation = {0.0f, 0.22f, 0.0f};
    parent->add(opsMesh);
}

} // namespace

Hangar::Hangar(MeridianMaterials& m) : Object("hangar") {
    buildHangar(this, m);
}

} // namespace game
