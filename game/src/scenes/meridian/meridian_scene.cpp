// Long Ascent — Meridian Launch Complex scene.
//
// Builds the complete local world: terrain and sea, launch pad, support site,
// vegetation, the Long Ascent 07 vehicle, environment group, the scaled-space
// Nerid planet and the flight controller. All geometry is generated at runtime.
#include "game/scenes/meridian/meridian_scene.hpp"

#include <cmath>
#include <algorithm>
#include <memory>
#include <vector>

#include "game/core/world_constants.hpp"
#include "game/flight/flight.hpp"
#include "game/objects/floodlight_mast/floodlight_mast.hpp"
#include "game/objects/ground_support/ground_support.hpp"
#include "game/objects/hangar/hangar.hpp"
#include "game/objects/launch_pad/launch_pad.hpp"
#include "game/objects/lightning_protection/lightning_protection.hpp"
#include "game/objects/nerid_planet/nerid_planet.hpp"
#include "game/objects/orbit_map/orbit_map.hpp"
#include "game/objects/rocket/rocket.hpp"
#include "game/objects/service_tower/service_tower.hpp"
#include "game/objects/tank_farm/tank_farm.hpp"
#include "game/objects/terrain/terrain.hpp"
#include "game/objects/vegetation/vegetation.hpp"
#include "game/objects/water_tower/water_tower.hpp"
#include "game/scenes/meridian/materials/materials.hpp"
#include "scenes/orbit/materials/earth_material.hpp"
#include "scenes/orbit/orbit_constants.hpp"
#include "scenes/orbit/textures/earth_textures.hpp"
#include "pookoo/scene.hpp"

#include "effects/effects.hpp"
#include "presets.hpp"

namespace game {

using namespace pookoo;

MeridianScene::MeridianScene() : GameScene("Meridian Launch Complex") {
    scene_.sky.azimuth = 1.35f;
    scene_.sky.elevation = 18.0f;
    scene_.sky.sunColor = {1.0f, 0.92f, 0.82f};
    scene_.sky.directIntensity = 8.6f;
    scene_.sky.skyIntensity = 1.25f;
    scene_.sky.mieScale = 0.55f;
    scene_.sky.rayleighScale = 1.25f;
    scene_.sky.mieG = 0.78f;
    scene_.sky.sunAngularRadius = 0.0064f;
    scene_.sky.sunDiskIntensity = 230.0f;
    scene_.sky.sunDiskScale = 1.0f;
    scene_.sky.cloudCoverage = 0.34f;
    scene_.sky.cloudDensity = 0.9f;
    scene_.sky.cloudAltitude = 2300.0f;
    scene_.sky.cloudThickness = 1750.0f;
    // Offset the world-space cloud field so a bank sits across Pad 01's
    // ascent corridor: the rocket visibly enters and exits cloud on the way up.
    scene_.sky.cloudOffset = {3939.0f, 1364.0f};
    scene_.sky.cloudSpeed = 0.0035f;
    scene_.sky.cloudScale = 1.65f;
    scene_.sky.cloudDetail = 0.82f;
    scene_.sky.cirrus = 0.46f;
    scene_.sky.cloudBias = 0.0f;
    scene_.sky.cloudSunTint = {1.0f, 0.88f, 0.76f};
    scene_.sky.cloudShade = {0.17f, 0.21f, 0.31f};
    scene_.sky.horizonHaze = 1.0f;

    scene_.fog.density = 0.00022f;
    scene_.fog.heightFalloff = 0.0018f;
    scene_.fog.baseHeight = 0.0f;
    scene_.fog.maxOpacity = 0.95f;
    scene_.fog.sunScatter = 1.0f;
    scene_.fog.color = {0.215f, 0.20f, 0.265f};

    scene_.post.exposure = 0.82f;
    scene_.post.bloomIntensity = 0.8f;
    scene_.post.bloomThreshold = 1.0f;
    scene_.post.bloomKnee = 0.55f;
    scene_.post.saturation = 1.14f;
    scene_.post.contrast = 0.25f;
    scene_.post.vignette = 0.26f;
    scene_.post.grain = 0.015f;
    scene_.post.chromaticAberration = 0.00075f;
    scene_.time = 0.0f;
    scene_.camera.near = 0.25f;
    scene_.camera.far = 45000.0f;
    const CameraPreset& hero = meridian::cameraPresets()[0];
    scene_.camera.setPose(hero.position, hero.target, hero.fovY);

    MeridianMaterials m = buildMeridianMaterials();

    // --- Landscape and sea ------------------------------------------------
    Terrain& terrain = createObject<Terrain>(m);
    scene_.terrainMap = terrain.shoreMap();
    scene_.terrainMapTransform = Terrain::shoreMapTransform();
    scene_.terrainMapRange = Terrain::shoreMapRange();

    // --- Launch complex ----------------------------------------------------
    (void)createObject<LaunchPad>(m);
    (void)createObject<Vegetation>(m);

    Rocket& rocket = createObject<Rocket>(m);
    rocket_ = &rocket;

    (void)createObject<ServiceTower>(m);
    (void)createObject<Hangar>(m);
    (void)createObject<TankFarm>(m);
    (void)createObject<WaterTower>(m);
    (void)createObject<LightningProtection>(m);

    // Floodlights around the complex and local fill lights.
    (void)createObject<FloodlightMast>(m, -68.0f, 34.0f, std::atan2(68.0f, -34.0f), 27.5f);
    (void)createObject<FloodlightMast>(m, 72.0f, 35.0f, std::atan2(-72.0f, -35.0f), 27.5f);
    scene_.addPointLight(PointLight{"flood-left", {-17.5f, 24.0f, 25.0f}, colorHex("#ffc58b"), 3100.0f, 78.0f});
    scene_.addPointLight(PointLight{"flood-right", {23.0f, 24.0f, 26.0f}, colorHex("#ffd2a2"), 2500.0f, 78.0f});
    scene_.addPointLight(PointLight{"tower-bank", {-14.0f, 58.0f, 12.0f}, colorHex("#ffd3a6"), 1900.0f, 62.0f});
    scene_.addPointLight(PointLight{"pad-bounce", {6.0f, 12.0f, 32.0f}, colorHex("#ffb878"), 900.0f, 52.0f});

    (void)createObject<GroundSupport>(m);

    // --- Particles ---------------------------------------------------------
    // Deluge steam and cold vapour are scene-level effects; the dynamic flight
    // smoke bank is appended after them and found by name by the flight code.
    meridian::addSteam(scene_);
    (void)meridian::addFlightSmoke(scene_);

    // Bundle all local set dressing and scenery. The flight hands this group off
    // to the scaled-space planet once the rocket clears the local terrain.
    environmentRoot_ = new Node("meridian-environment");
    const std::vector<Node*> snapshot = scene_.root.children;
    for (Node* node : snapshot) {
        if (node != rocket_) environmentRoot_->add(node);
    }
    scene_.root.add(environmentRoot_);

    // Created after the grouping so it stays outside the local environment.
    // Use the same satellite-textured Earth and tilt/spin rig as the orbit
    // scene so the high-altitude hand-off is a continuation of that world, not
    // a switch from real geography to a painted placeholder.
    const orbit::EarthTextureSet& earth = orbit::earthTextures();
    const bool realEarth = earth.ready();
    NeridPlanet& planet = realEarth
        ? createObject<NeridPlanet>(false, false)
        : createObject<NeridPlanet>(false, true);
    planet_ = &planet;
    Mesh* surface = planet.surface();
    if (surface && surface->material) {
        if (realEarth) {
            planet.setSurfaceMaterial(
                orbit::buildEarthMaterial(earth.day, earth.clouds, earth.night), true);
        } else {
            orbit::applyOrbitFallbackMaterial(surface->material);
        }
    }
    const orbit::EarthGlobeRig rig = orbit::attachEarthGlobe(planet, "meridian");
    earthSpin_ = rig.spin;
    if (Mesh* atmosphere = planet.atmosphere()) atmosphere->visible = !realEarth;

    // The projected-ascent map lives at the planet focus so the same camera
    // framing works from the pad through every staging event. It is hidden
    // until the map view is opened.
    OrbitMap& map = createObject<OrbitMap>("AS-07", true);
    orbitMap_ = &map;
    map.position = {0.0f, -PLANET_RADIUS, 0.0f};

    scene_.shadowBounds.min = {-66.0f, 0.0f, -70.0f};
    scene_.shadowBounds.max = {66.0f, 117.0f, 66.0f};
    scene_.hasShadowBounds = true;

    // Mirrors the old scene.userData handles for consumers that read them directly.
    scene_.userData["presets"] = const_cast<std::vector<CameraPreset>*>(&meridian::cameraPresets());
    scene_.userData["rocket"] = &rocket.handles();
    scene_.userData["environmentRoot"] = environmentRoot_;
    scene_.userData["planet"] = &planet;

    // Everything the flight controller needs is in place by now.
    flight_ = std::make_unique<RocketFlight>(*this);
}

MeridianScene::~MeridianScene() = default;

const std::vector<CameraPreset>& MeridianScene::cameraPresets() const {
    return meridian::cameraPresets();
}

void MeridianScene::update(float dt, float time) {
    GameScene::update(dt, time);
    if (earthSpin_) {
        earthSpin_->rotation.y = orbit::EARTH_SPIN_START - orbit::EARTH_SPIN_RATE * time;
    }
    if (flight_) flight_->update(dt, time);
    if (mapView_) {
        // applyEnvironment() can re-hide the globe at the local-world hand-off
        // boundaries. The map always needs the planet and a wide clip range,
        // regardless of the stage or altitude the flight happens to be at.
        if (environmentRoot_) environmentRoot_->visible = false;
        if (planet_) {
            planet_->visible = true;
            if (Mesh* atmosphere = planet_->atmosphere()) atmosphere->visible = false;
        }
        applyMapEnvironment();
        scene_.camera.near = 10.0f;
        scene_.camera.far = 8000000.0f;
    }
}

Rocket& MeridianScene::rocket() noexcept {
    return *rocket_;
}

const Rocket& MeridianScene::rocket() const noexcept {
    return *rocket_;
}

RocketFlight& MeridianScene::flight() noexcept {
    return *flight_;
}

const RocketFlight& MeridianScene::flight() const noexcept {
    return *flight_;
}

NeridPlanet& MeridianScene::planet() noexcept {
    return *planet_;
}

const NeridPlanet& MeridianScene::planet() const noexcept {
    return *planet_;
}

void MeridianScene::setMapView(bool visible) noexcept {
    if (visible == mapView_) return;
    mapView_ = visible;
    if (orbitMap_) orbitMap_->visible = visible;
    if (visible) {
        if (!mapPlanetSaved_ && planet_) {
            if (Mesh* surface = planet_->surface()) {
                if (surface->material) {
                    mapSavedPlanetClearcoat_ = surface->material->clearcoat;
                    surface->material->clearcoat = 1.0f;
                    mapPlanetSaved_ = true;
                }
            }
        }
        if (!mapEnvironmentSaved_) {
            mapSavedSky_ = scene_.sky;
            mapSavedFog_ = scene_.fog;
            mapEnvironmentSaved_ = true;
        }
        applyMapEnvironment();
        if (environmentRoot_) environmentRoot_->visible = false;
        if (planet_) {
            planet_->visible = true;
            if (Mesh* atmosphere = planet_->atmosphere()) atmosphere->visible = false;
        }
        scene_.camera.near = 10.0f;
        scene_.camera.far = 8000000.0f;
    } else {
        if (mapPlanetSaved_ && planet_) {
            if (Mesh* surface = planet_->surface()) {
                if (surface->material) surface->material->clearcoat = mapSavedPlanetClearcoat_;
            }
            mapPlanetSaved_ = false;
        }
        if (mapEnvironmentSaved_) {
            scene_.sky = mapSavedSky_;
            scene_.fog = mapSavedFog_;
            mapEnvironmentSaved_ = false;
        }
        const bool planetView = flight_ && flight_->planetViewActive();
        if (environmentRoot_) environmentRoot_->visible = !planetView;
        if (planet_) {
            planet_->visible = planetView;
            if (Mesh* atmosphere = planet_->atmosphere()) {
                atmosphere->visible = planetView && !planet_->usesSatelliteMaps();
            }
        }
        scene_.camera.near = 0.25f;
        scene_.camera.far = planetView ? PLANET_VIEW_FAR : 45000.0f;
    }
}

void MeridianScene::applyMapEnvironment() noexcept {
    // The launch map shares the orbit map's space backdrop: no daytime sky,
    // cloud deck or ground haze behind the projected trajectory. The flight
    // controller's applyEnvironment() runs every frame and writes these same
    // fields, so this is re-applied after it while the map is open.
    Sky& sky = scene_.sky;
    sky.skyIntensity = 0.0f;
    sky.starIntensity = std::max(sky.starIntensity, 1.95f);
    sky.cloudCoverage = 0.0f;
    sky.cloudDensity = 0.0f;
    sky.cloudThickness = 0.0f;
    sky.cloudSpeed = 0.0f;
    sky.cirrus = 0.0f;
    sky.horizonHaze = 0.0f;
    sky.sunDiskIntensity = 0.5f;
    // The map light is anchored to the viewer so the whole visible hemisphere
    // is daylit. Soften the key light to match that face-on angle: the direct
    // 8.6 of the launch scene would blow the clouds and land out to white.
    sky.directIntensity = 2.2f;
    scene_.fog.density = 0.0f;
    scene_.fog.maxOpacity = 0.0f;
    updateMapLighting();
}

void MeridianScene::updateMapLighting() noexcept {
    // A map camera can swing around the whole planet, so a fixed sun leaves
    // the globe on its night side at some angles: the procedural planet has
    // no city lights and the whole disc turns into a dark blue silhouette.
    // Keep the map's key light anchored to the viewing hemisphere (slightly
    // above and to one side of the camera) so land, ocean and cloud colours
    // remain readable from every orbit around the map.
    const Vec3 center{0.0f, -PLANET_RADIUS, 0.0f};
    Vec3 toCamera = v3Sub(scene_.camera.position, center);
    if (v3Len(toCamera) < 1.0f) return;
    toCamera = v3Normalize(toCamera);
    Vec3 right = v3Cross(toCamera, Vec3{0.0f, 1.0f, 0.0f});
    if (v3Len(right) < 1e-4f) right = Vec3{1.0f, 0.0f, 0.0f};
    else right = v3Normalize(right);
    Vec3 light = v3Add(v3Scale(toCamera, 0.88f), Vec3{0.0f, 0.32f, 0.0f});
    light = v3Normalize(v3Add(light, v3Scale(right, 0.18f)));
    scene_.sky.hasSunDirection = true;
    scene_.sky.sunDirectionValue = light;
}

void MeridianScene::syncOrbitMap() {
    if (!orbitMap_ || !flight_) return;
    updateMapLighting();
    orbitMap_->sync(flight_->orbitDisplay(), scene_.camera);
}

} // namespace game
