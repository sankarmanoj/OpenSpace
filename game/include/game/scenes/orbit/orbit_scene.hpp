// Long Ascent — Rocket Pod in Orbit scene.
#pragma once

#include <memory>
#include <vector>

#include "game/core/camera_preset.hpp"
#include "game/core/game_scene.hpp"

namespace game {

class NeridPlanet;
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

    /** Spin node the planet surface/atmosphere are parented under. */
    pookoo::Node* earthSpin() const noexcept { return earthSpin_; }
    /** Tilt node above the spin node. */
    pookoo::Node* earthTilt() const noexcept { return earthTilt_; }
    /** Scene point-light index of the engine light. */
    int engineLightIndex() const noexcept { return engineLightIndex_; }

private:
    NeridPlanet* planet_ = nullptr;
    RocketPod* pod_ = nullptr;
    pookoo::Node* earthTilt_ = nullptr;
    pookoo::Node* earthSpin_ = nullptr;
    int engineLightIndex_ = -1;
    std::unique_ptr<OrbitPodController> controller_;
};

} // namespace game
