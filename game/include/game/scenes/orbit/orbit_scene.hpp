// Long Ascent — Rocket Pod in Orbit scene.
#pragma once

#include <memory>
#include <vector>

#include "game/core/camera_preset.hpp"
#include "game/core/game_scene.hpp"

namespace game {

class NeridPlanet;
class OrbitMap;
class OrbitPodController;
class RocketPod;

class OrbitScene final : public GameScene {
public:
    OrbitScene();
    ~OrbitScene() override;

    const std::vector<CameraPreset>& cameraPresets() const override;
    void update(float dt, float time) override;

    OrbitPodController& controller() noexcept;
    const OrbitPodController& controller() const noexcept;

    RocketPod& pod() noexcept;
    const RocketPod& pod() const noexcept;

    NeridPlanet& planet() noexcept;
    const NeridPlanet& planet() const noexcept;

    OrbitMap& orbitMap() noexcept;
    const OrbitMap& orbitMap() const noexcept;

    /** Show/hide the full-orbit map overlay and set the wide map clipping range. */
    void setMapView(bool visible) noexcept;
    bool mapView() const noexcept { return mapView_; }

    /** Refresh the orbit overlay with the latest elements and camera pose. */
    void syncOrbitMap();
    void updateMapLighting() noexcept;

    /** Spin node the planet surface/atmosphere are parented under. */
    pookoo::Node* earthSpin() const noexcept { return earthSpin_; }
    /** Tilt node above the spin node. */
    pookoo::Node* earthTilt() const noexcept { return earthTilt_; }
    /** Scene point-light index of the engine light. */
    int engineLightIndex() const noexcept { return engineLightIndex_; }

private:
    NeridPlanet* planet_ = nullptr;
    RocketPod* pod_ = nullptr;
    OrbitMap* orbitMap_ = nullptr;
    bool mapView_ = false;
    bool mapSunSaved_ = false;
    bool mapSavedHasSunDirection_ = false;
    pookoo::Vec3 mapSavedSunDirection_{0.0f, 0.0f, -1.0f};
    float mapSavedDirectIntensity_ = 0.0f;
    bool mapPlanetSaved_ = false;
    float mapSavedPlanetClearcoat_ = 0.0f;
    pookoo::Node* earthTilt_ = nullptr;
    pookoo::Node* earthSpin_ = nullptr;
    int engineLightIndex_ = -1;
    std::unique_ptr<OrbitPodController> controller_;
};

} // namespace game
