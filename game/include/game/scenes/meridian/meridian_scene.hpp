// Long Ascent — Meridian Launch Complex scene.
#pragma once

#include <memory>
#include <vector>

#include "game/core/camera_preset.hpp"
#include "game/core/game_scene.hpp"

namespace game {

class NeridPlanet;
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

    pookoo::Node* environmentRoot() const noexcept { return environmentRoot_; }

private:
    Rocket* rocket_ = nullptr;
    NeridPlanet* planet_ = nullptr;
    pookoo::Node* environmentRoot_ = nullptr;
    std::unique_ptr<RocketFlight> flight_;
};

} // namespace game
