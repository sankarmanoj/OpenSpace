// Long Ascent — Meridian floodlight mast.
#include "game/objects/floodlight_mast/floodlight_mast.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "game/common/part_map.hpp"
#include "game/objects/terrain/terrain.hpp"
#include "game/scenes/meridian/materials/materials.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"

namespace game {

using namespace pookoo;

namespace {

void buildFloodlight(Node* parent, MeridianMaterials& m, float x, float z, float yaw, float height = 27.0f) {
    PartMap pm;
    pm.get(m.apron).addBox(2.2f, 0.55f, 2.2f, m4Translation(0.0f, 0.27f, 0.0f));
    pm.get(m.towerSteel).addCylinder(0.42f, 0.3f, height, 18, m4Translation(0.0f, 0.6f + height / 2.0f, 0.0f));
    pm.get(m.towerSteel).addBox(0.72f, 0.14f, 0.72f, m4Translation(0.0f, 0.85f, 0.0f));
    // Ladder cage.
    for (float sx : {-0.16f, 0.16f}) {
        pm.get(m.rawSteel).addBox(0.05f, height - 2.0f, 0.05f, m4Translation(sx, height * 0.5f, 0.5f));
    }
    for (float y = 2.0f; y < height - 1.0f; y += 1.5f) {
        pm.get(m.rawSteel).addBox(0.36f, 0.05f, 0.05f, m4Translation(0.0f, y, 0.5f));
    }
    // Lamp truss.
    const float barY = height + 0.25f;
    pm.get(m.towerDark).addBox(7.0f, 0.32f, 0.5f, m4Translation(0.0f, barY, 0.1f));
    pm.get(m.towerDark).addBeam({-2.2f, barY - 0.2f, 0.0f}, {0.0f, barY - 1.7f, 0.1f}, 0.12f, 0.12f);
    pm.get(m.towerDark).addBeam({2.2f, barY - 0.2f, 0.0f}, {0.0f, barY - 1.7f, 0.1f}, 0.12f, 0.12f);
    for (int i = 0; i < 6; i++) {
        const float lx = -2.85f + float(i) * 1.14f;
        pm.get(m.towerDark).addBox(0.94f, 0.64f, 0.62f, m4Translation(lx, barY + 0.38f, 0.26f));
        pm.get(m.lampWarm).addBox(0.8f, 0.5f, 0.12f, m4Translation(lx, barY + 0.38f, 0.63f));
    }
    const float baseY = std::max(terrainHeight(x, z), 0.0f);
    const std::vector<Mesh*> meshes = pm.finish(parent, {x, baseY, z}, "floodlight-");
    for (Mesh* mesh : meshes) mesh->rotation = {0.0f, yaw, 0.0f};
}

} // namespace

FloodlightMast::FloodlightMast(MeridianMaterials& m, float x, float z, float yaw, float height)
    : Object("floodlight-mast") {
    buildFloodlight(this, m, x, z, yaw, height);
}

} // namespace game
