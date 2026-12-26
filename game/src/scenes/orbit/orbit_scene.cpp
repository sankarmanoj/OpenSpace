// Long Ascent — Rocket Pod in Orbit scene (C++ implementation).
//
// A free-flying crewed rocket pod (RP-01) keeps station in low orbit above the
// 600 km Earth globe: a ceramic command capsule with crew windows and a
// docking collar sits on a gold-foil service module, two solar wings and a
// single vacuum engine. The planet turns beneath it while the pod makes a
// slow roll, and a navigation strobe pulses on the capsule shoulder.
//
// World units are metres, Y is up. The planet centre sits at y = -PLANET_RADIUS
// so the pod lives at y = ORBIT_ALTITUDE and the scaled-space planet shader
// reads the camera's altitude directly, exactly as it does at the end of a
// Long Ascent flight. The globe itself is textured from NASA Blue Marble day
// and night imagery with a separate satellite cloud layer.
#include "game/scenes/orbit/orbit_scene.hpp"

#include <memory>
#include <vector>

#include "game/core/world_constants.hpp"
#include "game/objects/nerid_planet/nerid_planet.hpp"
#include "game/objects/orbit_map/orbit_map.hpp"
#include "game/objects/rocket_pod/rocket_pod.hpp"
#include "game/scenes/orbit/orbit_controller.hpp"
#include "materials/earth_material.hpp"
#include "orbit_constants.hpp"
#include "textures/earth_textures.hpp"
#include "pookoo/material.hpp"
#include "pookoo/scene.hpp"

namespace game {

using namespace pookoo;

OrbitScene::OrbitScene() : GameScene("Rocket Pod in Orbit") {
    Scene& world = scene();

    // The default framing looks up at the terminator side of the pod, toward
    // the sun over the planet's limb. The real sun direction still lights the
    // Earth below; the pod is rim-lit against the bright orbital horizon.
    world.sky.azimuth = 1.95f;
    world.sky.elevation = 20.0f;
    world.sky.sunColor = {1.0f, 0.95f, 0.88f};
    world.sky.directIntensity = 7.6f;
    // In orbit there is no atmospheric horizon: the planet's own limb haze is
    // the only airglow. A non-zero gradient here would paint a warm horizontal
    // band across the space above the limb when the camera looks toward the sun.
    world.sky.skyIntensity = 0.0f;
    world.sky.mieScale = 0.55f;
    world.sky.rayleighScale = 1.25f;
    world.sky.mieG = 0.78f;
    world.sky.sunAngularRadius = 0.0072f;
    // The bloom prefilter masks the physical disc so it stays a crisp,
    // perfectly round sun rather than a smeared halo. The frame supplies
    // sunColor * directIntensity, so this small multiplier keeps the white-hot
    // centre and the limb shading both visible after tone mapping.
    world.sky.sunDiskIntensity = 0.5f;
    world.sky.sunDiskScale = 1.0f;
    // No atmosphere deck: the volumetric cloud pass retires and the planet's
    // own painted cloud field carries the weather.
    world.sky.cloudCoverage = 0.0f;
    world.sky.cloudDensity = 0.0f;
    world.sky.cloudThickness = 0.0f;
    world.sky.cloudSpeed = 0.0f;
    world.sky.cirrus = 0.0f;
    world.sky.cloudOffset = {0.0f, 0.0f};
    world.sky.horizonHaze = 0.0f;
    world.sky.starIntensity = 1.95f;

    world.fog.density = 0.0f;
    world.fog.heightFalloff = 0.0005f;
    world.fog.maxOpacity = 0.0f;
    world.fog.sunScatter = 0.0f;
    world.fog.color = {0.02f, 0.03f, 0.05f};

    world.post.exposure = 0.82f;
    world.post.bloomIntensity = 0.56f;
    world.post.bloomThreshold = 1.0f;
    world.post.bloomKnee = 0.5f;
    world.post.saturation = 1.10f;
    world.post.contrast = 0.22f;
    world.post.vignette = 0.28f;
    world.post.grain = 0.012f;
    // No chromatic fringing on the sun: a perfect disc should keep a clean edge.
    world.post.chromaticAberration = 0.0f;

    world.time = 0.0f;
    world.camera.near = 0.8f;
    world.camera.far = PLANET_VIEW_FAR;

    // ---- The turning Earth globe -----------------------------------------
    const orbit::EarthTextureSet& earth = orbit::earthTextures();
    const bool realEarth = earth.ready();

    // When the satellite maps load, skip generating the procedural Nerid
    // atlas and give the planet the Earth material. When they fail, generate
    // the atlas so the shared-mask fallback below still has its day/night maps.
    NeridPlanet& planet = realEarth
        ? createObject<NeridPlanet>(true, false)
        : createObject<NeridPlanet>(true, true);
    planet_ = &planet;
    Mesh* surface = planet.surface();
    Mesh* atmosphere = planet.atmosphere();

    if (surface && surface->material) {
        if (realEarth) {
            planet.setSurfaceMaterial(orbit::buildEarthMaterial(earth.day, earth.clouds, earth.night), true);
        } else {
            orbit::applyOrbitFallbackMaterial(surface->material);
        }
    }

    // Spin the globe around its geographic pole rather than around the world
    // up axis. The tilt puts the Sahara and Mediterranean under the pod at
    // start-up, with Europe toward the horizon. The surface and atmosphere
    // meshes are moved under this tilt/spin pair and stay centred on the
    // planet's centre at y = -PLANET_RADIUS.
    const orbit::EarthGlobeRig rig = orbit::attachEarthGlobe(planet, "orbit");
    earthTilt_ = rig.tilt;
    earthSpin_ = rig.spin;
    // The shared 70 km additive shell is sized for the high-altitude flight
    // hand-off. Seen from low orbit it reads as a second blue disc hovering
    // above the globe, so the planet shader's own limb haze is the airglow.
    if (atmosphere) atmosphere->visible = false;

    // ---- The rocket pod ---------------------------------------------------
    RocketPod& pod = createObject<RocketPod>();
    pod_ = &pod;
    pod.position = {0.0f, ORBIT_ALTITUDE, 0.0f};
    pod.rotation = {orbit::POD_PITCH_START, orbit::POD_YAW_START, orbit::POD_ROLL_START};

    OrbitMap& map = createObject<OrbitMap>();
    orbitMap_ = &map;
    map.position = {0.0f, -PLANET_RADIUS, 0.0f};

    // A cool planet-shine fill under the pod keeps the shaded service module
    // and nozzle readable without flattening the single-sun key light.
    world.addPointLight(PointLight{"orbit-planetshine", {1.5f, ORBIT_ALTITUDE - 8.0f, 4.0f},
                                   colorHex("#6f8fd4"), 70.0f, 30.0f});
    world.addPointLight(PointLight{"orbit-rim", {-5.0f, ORBIT_ALTITUDE + 2.5f, -3.0f},
                                   colorHex("#ffb377"), 13.0f, 20.0f});
    // The default framing looks toward the sun, so the pod's earth-facing side
    // is in shadow. A soft blue fill from the sunlit planet keeps the capsule,
    // gold foil and service-module detail readable against the black sky.
    world.addPointLight(PointLight{"orbit-earthshine", {-4.4f, ORBIT_ALTITUDE + 1.6f, -1.8f},
                                   colorHex("#9db9ea"), 42.0f, 24.0f});
    engineLightIndex_ = int(world.pointLights.size());
    world.addPointLight(PointLight{"orbit-engine", {0.0f, ORBIT_ALTITUDE - 4.0f, 0.0f},
                                   colorHex("#b9d4ff"), 0.0f, 18.0f});

    // Tight self-shadow bounds: a pod-sized sun map gives crisp contact
    // shadows on the capsule, tanks and solar-wing roots. The large default
    // padding is meant for the launch complex, not a ten-metre vehicle.
    world.shadowBounds.min = {-5.5f, ORBIT_ALTITUDE - 3.9f, -2.2f};
    world.shadowBounds.max = {5.5f, ORBIT_ALTITUDE + 3.8f, 2.2f};
    world.shadowPadXZ = 1.4f;
    world.shadowPadY = 1.2f;
    world.hasShadowBounds = true;

    const CameraPreset& hero = cameraPresets()[0];
    world.camera.setPose(hero.position, hero.target, hero.fovY);

    controller_ = std::make_unique<OrbitPodController>(*this);
}

OrbitScene::~OrbitScene() = default;

const std::vector<CameraPreset>& OrbitScene::cameraPresets() const {
    static const std::vector<CameraPreset> presets = {
        {"orbit", "Orbit", "EARTH · LOW ORBIT", "Rocket Pod in Orbit", "40 KM · STABLE ORBIT",
         "A crewed rocket pod keeps station 40 kilometres above Earth with the sun in view, its ceramic capsule, gold-foil service module and vacuum engine picked out by earthshine above the day-lit limb.",
         {-11.60f, ORBIT_ALTITUDE + 0.80f, -4.62f}, {0.0f, ORBIT_ALTITUDE + 0.15f, 0.0f}, 64.0f,
         {0.012f, 0.006f, 0.035f}},
        {"limb", "Limb", "ORBITAL MORNING · THE LIMB", "The Blue Limb", "HORIZON · 1,050 KM",
         "Airglow traces the planet's edge while open ocean and island chains slide beneath the pod's solar wings.",
         {9.0f, ORBIT_ALTITUDE + 8.65f, 9.5f}, {0.0f, ORBIT_ALTITUDE + 0.15f, 0.0f}, 44.0f,
         {0.010f, 0.006f, 0.030f}},
        {"pod", "Pod", "RP-01 · CREW VEHICLE", "Rocket Pod RP-01", "CREW OF THREE · NOMINAL",
         "Docking collar, four crew windows, RCS quads and a gold-foil service module, wrapped around a single vacuum engine.",
         {5.2f, ORBIT_ALTITUDE + 4.35f, 6.8f}, {0.0f, ORBIT_ALTITUDE + 0.0f, 0.0f}, 46.0f,
         {0.009f, 0.006f, 0.030f}},
        {"planet", "Planet", "EARTH · LOW-ORBIT VIEW", "Earth from Low Orbit", "DAYSIDE · WEATHER",
         "The globe turns under the pod: real coastlines, weather systems and the lights of the night side beyond the terminator.",
         {18.0f, ORBIT_ALTITUDE + 25.0f, 21.0f}, {0.0f, ORBIT_ALTITUDE + 0.15f, 0.0f}, 47.0f,
         {0.008f, 0.005f, 0.035f}},
        {"terminator", "Terminator", "SHADOW SIDE · ORBITAL DAWN", "Terminator Pass", "CITY LIGHTS · ORBIT NIGHT",
         "The pod crosses the terminator, city lights waking beneath broken cloud as the blue limb fades into the stars.",
         {-9.0f, ORBIT_ALTITUDE + 12.0f, 10.0f}, {0.0f, ORBIT_ALTITUDE + 0.10f, 0.0f}, 44.0f,
         {0.011f, 0.006f, 0.030f}},
        {"map", "Map", "EARTH · ORBIT MAP", "The Complete Orbit", "APOAPSIS · PERIAPSIS · RP-01",
         "The full orbital ellipse around Earth, with the pod's attitude, apoapsis and periapsis marked.",
         // Pan the map into the free area to the right of the HUD card so the
         // left apsis label is not hidden behind it.
         {-400000.0f, -PLANET_RADIUS + 230000.0f, 2200000.0f}, {-400000.0f, -PLANET_RADIUS, 0.0f}, 50.0f,
         {0.004f, 0.002f, 0.04f}},
    };
    return presets;
}

void OrbitScene::update(float dt, float time) {
    GameScene::update(dt, time);
    if (controller_) controller_->update(dt);
    if (mapView_) syncOrbitMap();
}

OrbitPodController& OrbitScene::controller() noexcept {
    return *controller_;
}

const OrbitPodController& OrbitScene::controller() const noexcept {
    return *controller_;
}

RocketPod& OrbitScene::pod() noexcept {
    return *pod_;
}

const RocketPod& OrbitScene::pod() const noexcept {
    return *pod_;
}

NeridPlanet& OrbitScene::planet() noexcept {
    return *planet_;
}

const NeridPlanet& OrbitScene::planet() const noexcept {
    return *planet_;
}

OrbitMap& OrbitScene::orbitMap() noexcept {
    return *orbitMap_;
}

const OrbitMap& OrbitScene::orbitMap() const noexcept {
    return *orbitMap_;
}

void OrbitScene::setMapView(bool visible) noexcept {
    mapView_ = visible;
    if (orbitMap_) orbitMap_->visible = visible;
    if (visible) {
        if (!mapSunSaved_) {
            mapSavedHasSunDirection_ = scene_.sky.hasSunDirection;
            mapSavedSunDirection_ = scene_.sky.sunDirectionValue;
            mapSavedDirectIntensity_ = scene_.sky.directIntensity;
            mapSunSaved_ = true;
        }
        if (!mapPlanetSaved_ && planet_) {
            if (Mesh* surface = planet_->surface()) {
                if (surface->material) {
                    mapSavedPlanetClearcoat_ = surface->material->clearcoat;
                    surface->material->clearcoat = 1.0f;
                    mapPlanetSaved_ = true;
                }
            }
        }
        // The map camera sits far enough out to frame the whole orbit; widen
        // the depth range so the far side of the planet is not clipped.
        scene_.camera.near = 10.0f;
        scene_.camera.far = 8000000.0f;
        updateMapLighting();
    } else {
        if (mapSunSaved_) {
            scene_.sky.hasSunDirection = mapSavedHasSunDirection_;
            scene_.sky.sunDirectionValue = mapSavedSunDirection_;
            scene_.sky.directIntensity = mapSavedDirectIntensity_;
            mapSunSaved_ = false;
        }
        if (mapPlanetSaved_ && planet_) {
            if (Mesh* surface = planet_->surface()) {
                if (surface->material) surface->material->clearcoat = mapSavedPlanetClearcoat_;
            }
            mapPlanetSaved_ = false;
        }
        scene_.camera.near = 0.8f;
        scene_.camera.far = PLANET_VIEW_FAR;
    }
}

void OrbitScene::syncOrbitMap() {
    if (!orbitMap_ || !controller_) return;
    updateMapLighting();
    orbitMap_->sync(controller_->orbitDisplay(), scene_.camera);
}

void OrbitScene::updateMapLighting() noexcept {
    // The real Earth map goes dark on the night side as the map camera orbits,
    // losing its geographic colour apart from sparse city lights. Keep a
    // camera-anchored key light while the map is open so the visible hemisphere
    // stays daylit from every angle; the scene's real sun is restored when the
    // map closes.
    if (!mapView_) return;
    scene_.sky.directIntensity = 2.2f;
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

} // namespace game
