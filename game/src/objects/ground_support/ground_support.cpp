// Long Ascent — Meridian ground support vehicles and equipment.
#include "game/objects/ground_support/ground_support.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "game/common/part_map.hpp"
#include "game/scenes/meridian/materials/materials.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"

namespace game {

using namespace pookoo;

namespace {

void addWheel(PartMap& pm, MeridianMaterials& m, float x, float z, float y, float radius = 0.55f,
              float width = 0.42f, bool dual = false) {
    const Mat4 rot = m4RotationZ(-PI / 2.0f);
    pm.get(m.tire).add(cylinderGeometry(radius, radius, width, 24, true), m4Mul(m4Translation(x, y + radius, z), rot));
    pm.get(m.truckSteel).add(cylinderGeometry(radius * 0.5f, radius * 0.5f, width + 0.04f, 20, true),
                             m4Mul(m4Translation(x, y + radius, z), rot));
    if (dual) {
        const float signX = x > 0 ? 1.0f : (x < 0 ? -1.0f : 0.0f);
        const float x2 = x + signX * (width + 0.06f);
        pm.get(m.tire).add(cylinderGeometry(radius, radius, width, 24, true), m4Mul(m4Translation(x2, y + radius, z), rot));
        pm.get(m.truckSteel).add(cylinderGeometry(radius * 0.5f, radius * 0.5f, width + 0.04f, 20, true),
                                 m4Mul(m4Translation(x2, y + radius, z), rot));
    }
}

void buildTanker(Node* parent, MeridianMaterials& m, const Vec3& position, float yaw, const std::string& name,
                 Material* accent = nullptr) {
    PartMap pm;
    Material* paint = accent ? accent : m.truckWhite;
    const auto T = [](float x, float y, float z) { return m4Translation(x, y, z); };
    // Chassis and frame rails.
    pm.get(m.darkTrim).addBox(2.3f, 0.34f, 9.3f, T(0.0f, 1.05f, 0.1f));
    for (float sx : {-0.82f, 0.82f}) {
        pm.get(m.truckSteel).addBox(0.14f, 0.4f, 9.2f, T(sx, 0.86f, 0.1f));
    }
    // Tractor cab and hood.
    pm.get(paint).addBox(2.42f, 2.3f, 2.2f, T(0.0f, 2.1f, -3.65f));
    pm.get(paint).addBox(2.36f, 1.25f, 1.25f, T(0.0f, 1.54f, -5.0f));
    pm.get(m.glassDark).addBox(2.12f, 0.82f, 0.09f, T(0.0f, 2.5f, -4.78f));
    for (float sx : {-1.0f, 1.0f}) {
        pm.get(m.glassDark).addBox(0.06f, 0.72f, 1.0f, T(sx * 1.19f, 2.45f, -3.55f));
        pm.get(m.darkTrim).addBox(0.18f, 0.42f, 0.1f, T(sx * 1.38f, 2.35f, -4.55f));
        pm.get(m.darkTrim).addBox(0.1f, 0.08f, 0.35f, T(sx * 1.28f, 2.55f, -4.55f));
    }
    pm.get(m.darkTrim).addBox(1.3f, 0.46f, 0.1f, T(0.0f, 1.72f, -5.62f));
    for (int i = -2; i <= 2; i++) {
        pm.get(m.truckSteel).addBox(0.08f, 0.4f, 0.12f, T(float(i) * 0.26f, 1.72f, -5.66f));
    }
    pm.get(m.darkTrim).addBox(2.46f, 0.34f, 0.3f, T(0.0f, 0.85f, -5.75f));
    for (float sx : {-0.88f, 0.88f}) {
        pm.get(m.lampWarm).addBox(0.38f, 0.2f, 0.08f, T(sx, 1.33f, -5.69f));
    }
    for (float sx : {-0.65f, 0.0f, 0.65f}) {
        pm.get(m.lampWarm).addBox(0.16f, 0.09f, 0.14f, T(sx, 3.3f, -4.6f));
    }
    pm.get(paint).addBox(2.3f, 0.55f, 0.2f, T(0.0f, 1.0f, -3.0f));
    // Cylindrical cargo tank with bands, walkway and rear ladder.
    Material* tankMat = m.tankWhite2;
    const Mat4 rx = m4RotationX(PI / 2.0f);
    pm.get(tankMat).add(cylinderGeometry(1.12f, 1.12f, 6.4f, 40, true), m4Mul(T(0.0f, 2.42f, 1.45f), rx));
    pm.get(m.tankOrange).add(cylinderGeometry(1.145f, 1.145f, 0.36f, 40, false), m4Mul(T(0.0f, 2.42f, -0.35f), rx));
    pm.get(m.tankBlue2).add(cylinderGeometry(1.145f, 1.145f, 0.46f, 40, false), m4Mul(T(0.0f, 2.42f, 3.1f), rx));
    pm.get(m.rawSteel).add(cylinderGeometry(1.16f, 1.16f, 0.12f, 40, false), m4Mul(T(0.0f, 2.42f, -1.72f), rx));
    pm.get(m.rawSteel).add(cylinderGeometry(1.16f, 1.16f, 0.12f, 40, false), m4Mul(T(0.0f, 2.42f, 4.62f), rx));
    pm.get(m.darkTrim).addBox(0.82f, 0.07f, 5.0f, T(0.0f, 3.58f, 1.5f));
    pm.get(m.darkTrim).addBox(0.07f, 0.7f, 0.07f, T(0.55f, 3.9f, -0.5f));
    pm.get(m.darkTrim).addBox(0.07f, 0.7f, 0.07f, T(0.55f, 3.9f, 3.4f));
    pm.get(m.darkTrim).addBox(0.07f, 0.07f, 3.9f, T(0.55f, 4.25f, 1.45f));
    for (float z = -1.2f; z <= 4.0f; z += 0.45f) {
        pm.get(m.truckSteel).addBox(0.05f, 0.04f, 0.32f, T(0.93f, 0.98f, z));
    }
    // Rear bumper and hoses.
    pm.get(m.darkTrim).addBox(2.35f, 0.28f, 0.28f, T(0.0f, 0.95f, 4.92f));
    pm.get(m.darkTrim).addBox(0.16f, 0.42f, 0.1f, T(-1.06f, 1.1f, 4.96f));
    pm.get(m.darkTrim).addBox(0.16f, 0.42f, 0.1f, T(1.06f, 1.1f, 4.96f));
    for (int i = 0; i < 5; i++) {
        pm.get(m.truckSteel).addBox(0.06f, 0.06f, 0.6f, T(0.0f, 0.35f + float(i) * 0.2f, 4.85f));
    }
    // Wheels: steering axle, drive axle, trailer axle.
    for (float sx : {-1.13f, 1.13f}) {
        addWheel(pm, m, sx, -4.4f, 0.0f);
        addWheel(pm, m, sx, 1.85f, 0.0f, 0.55f, 0.42f, true);
        addWheel(pm, m, sx, 3.45f, 0.0f, 0.55f, 0.42f, true);
    }
    // Side under-run guards and tanks.
    pm.get(m.darkTrim).addBox(0.08f, 0.45f, 2.6f, T(-1.22f, 1.0f, 0.2f));
    pm.get(m.darkTrim).addBox(0.08f, 0.45f, 2.6f, T(1.22f, 1.0f, 0.2f));
    const std::vector<Mesh*> meshes = pm.finish(parent, {0.0f, 0.0f, 0.0f}, name + "-");
    for (Mesh* mesh : meshes) {
        mesh->position = position;
        mesh->rotation = {0.0f, yaw, 0.0f};
    }
}

void buildPickup(Node* parent, MeridianMaterials& m, const Vec3& position, float yaw, const std::string& name,
                 Material* accent = nullptr) {
    PartMap pm;
    Material* paint = accent ? accent : m.truckWhite;
    const auto T = [](float x, float y, float z) { return m4Translation(x, y, z); };
    pm.get(m.darkTrim).addBox(1.84f, 0.28f, 4.9f, T(0.0f, 0.72f, 0.0f));
    pm.get(paint).addBox(1.9f, 0.72f, 4.8f, T(0.0f, 1.12f, 0.0f));
    // Cab.
    pm.get(paint).addBox(1.86f, 0.95f, 2.1f, T(0.0f, 1.85f, -0.45f));
    pm.get(m.glassDark).addBox(1.7f, 0.66f, 0.07f, T(0.0f, 1.98f, -1.52f));
    for (float sx : {-1.0f, 1.0f}) {
        pm.get(m.glassDark).addBox(0.05f, 0.58f, 1.05f, T(sx * 0.925f, 1.98f, -0.45f));
    }
    pm.get(m.glassDark).addBox(1.7f, 0.58f, 0.07f, T(0.0f, 1.98f, 0.61f));
    // Bed.
    pm.get(m.darkTrim).addBox(1.75f, 0.06f, 2.1f, T(0.0f, 1.5f, 1.32f));
    for (float sx : {-1.0f, 1.0f}) {
        pm.get(paint).addBox(0.1f, 0.5f, 2.1f, T(sx * 0.9f, 1.75f, 1.32f));
    }
    pm.get(paint).addBox(1.9f, 0.5f, 0.1f, T(0.0f, 1.75f, 2.38f));
    pm.get(m.truckSteel).addBox(1.5f, 0.28f, 0.5f, T(0.0f, 1.72f, 0.95f));
    // Roof beacon and lights.
    pm.get(m.lampWarm).addBox(0.34f, 0.14f, 0.2f, T(0.0f, 2.4f, -0.55f));
    for (float sx : {-0.62f, 0.62f}) {
        pm.get(m.lampWarm).addBox(0.32f, 0.18f, 0.08f, T(sx, 1.22f, -2.42f));
        pm.get(m.lampRed).addBox(0.26f, 0.16f, 0.08f, T(sx, 1.22f, 2.44f));
    }
    pm.get(m.darkTrim).addBox(1.86f, 0.26f, 0.2f, T(0.0f, 0.74f, -2.5f));
    pm.get(m.darkTrim).addBox(1.86f, 0.26f, 0.2f, T(0.0f, 0.74f, 2.48f));
    pm.get(m.darkTrim).addBox(0.55f, 0.28f, 0.08f, T(0.0f, 1.25f, -2.43f));
    for (float sx : {-0.94f, 0.94f}) {
        addWheel(pm, m, sx, -1.55f, 0.0f, 0.45f, 0.32f);
        addWheel(pm, m, sx, 1.55f, 0.0f, 0.45f, 0.32f);
    }
    // Mirrors and a roof rack.
    for (float sx : {-1.0f, 1.0f}) {
        pm.get(m.darkTrim).addBox(0.16f, 0.2f, 0.08f, T(sx * 1.05f, 1.95f, -1.38f));
    }
    pm.get(m.darkTrim).addBox(1.4f, 0.07f, 1.5f, T(0.0f, 2.37f, -0.45f));
    const std::vector<Mesh*> meshes = pm.finish(parent, {0.0f, 0.0f, 0.0f}, name + "-");
    for (Mesh* mesh : meshes) {
        mesh->position = position;
        mesh->rotation = {0.0f, yaw, 0.0f};
    }
}

void buildGroundSupport(Node* parent, MeridianMaterials& m) {
    // Fuel tanker descending the service road toward the pad.
    buildTanker(parent, m, {44.0f, 0.028f, 55.0f}, -0.88f, "tanker");
    // White utility pickups parked on the apron.
    buildPickup(parent, m, {19.5f, 0.02f, 53.5f}, 1.35f, "pickup-a");
    buildPickup(parent, m, {58.0f, 0.027f, 35.5f}, -0.55f, "pickup-b");
    // Equipment containers and cable reels near the apron edge.
    PartMap pm;
    pm.get(m.truckOrange).addBox(6.1f, 2.6f, 2.44f, m4Mul(m4Translation(47.0f, 1.32f, 27.0f), m4RotationY(0.2f)));
    pm.get(m.truckWhite).addBox(6.1f, 2.6f, 2.44f, m4Mul(m4Translation(48.2f, 4.02f, 27.5f), m4RotationY(0.2f)));
    pm.get(m.truckSteel).addBox(6.0f, 0.16f, 2.42f, m4Mul(m4Translation(47.0f, 2.54f, 27.0f), m4RotationY(0.2f)));
    pm.get(m.buildingGray).addBox(2.4f, 2.2f, 2.4f, m4Mul(m4Translation(55.0f, 1.12f, 34.5f), m4RotationY(-0.35f)));
    pm.get(m.hazardYellow).addBox(2.2f, 0.7f, 1.4f, m4Mul(m4Translation(51.8f, 0.37f, 34.0f), m4RotationY(0.1f)));
    // Cable reels.
    for (const Vec2& reel : {Vec2{43.0f, 34.0f}, Vec2{45.8f, 36.2f}}) {
        pm.get(m.darkTrim).add(cylinderGeometry(1.6f, 1.6f, 0.45f, 28, true),
            m4Mul(m4Translation(reel.x, 1.66f, reel.y), m4RotationZ(-PI / 2.0f)));
        pm.get(m.towerSteel).add(cylinderGeometry(0.35f, 0.35f, 1.25f, 16, true),
            m4Mul(m4Translation(reel.x, 1.66f, reel.y), m4RotationZ(-PI / 2.0f)));
    }
    pm.finish(parent, {0.0f, 0.0f, 0.0f}, "gse-");
}

} // namespace

GroundSupport::GroundSupport(MeridianMaterials& m) : Object("ground-support") {
    buildGroundSupport(this, m);
}

} // namespace game
