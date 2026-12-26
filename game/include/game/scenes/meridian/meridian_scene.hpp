// Long Ascent — Meridian Launch Complex scene.
#pragma once

#include <memory>
#include <vector>

#include "game/core/camera_preset.hpp"
#include "game/core/game_scene.hpp"

namespace game {

class NeridPlanet;
class OrbitMap;
class Rocket;
class RocketFlight;

class MeridianScene final : public GameScene {
public:
    MeridianScene();
    ~MeridianScene() override;

    const std::vector<CameraPreset>& cameraPresets() const override;
    void update(float dt, float time) override;

    Rocket& rocket() noexcept;
    const Rocket& rocket() const noexcept;

    RocketFlight& flight() noexcept;
    const RocketFlight& flight() const noexcept;

    NeridPlanet& planet() noexcept;
    const NeridPlanet& planet() const noexcept;

    OrbitMap& orbitMap() noexcept { return *orbitMap_; }
    const OrbitMap& orbitMap() const noexcept { return *orbitMap_; }

    /** Show/hide the projected-ascent map (usable before, during and after staging). */
    void setMapView(bool visible) noexcept;
    bool mapView() const noexcept { return mapView_; }
    /** Refresh the map overlay from the current flight state and camera. */
    void syncOrbitMap();
    void applyMapEnvironment() noexcept;
    void updateMapLighting() noexcept;

    pookoo::Node* environmentRoot() const noexcept { return environmentRoot_; }

private:
    Rocket* rocket_ = nullptr;
    NeridPlanet* planet_ = nullptr;
    OrbitMap* orbitMap_ = nullptr;
    bool mapView_ = false;
    bool mapPlanetSaved_ = false;
    float mapSavedPlanetClearcoat_ = 0.0f;
    pookoo::Sky mapSavedSky_{};
    pookoo::Fog mapSavedFog_{};
    bool mapEnvironmentSaved_ = false;
    pookoo::Node* environmentRoot_ = nullptr;
    pookoo::Node* earthSpin_ = nullptr;
    std::unique_ptr<RocketFlight> flight_;
};

} // namespace game
