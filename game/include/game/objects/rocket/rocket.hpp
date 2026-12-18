// Long Ascent — the Long Ascent 07 launch vehicle.
#pragma once

#include <vector>

#include "game/core/object.hpp"
#include "pookoo/math.hpp"

namespace game {

struct MeridianMaterials;

struct RocketStageHandles {
    pookoo::Node* node = nullptr;
    pookoo::Node* flame = nullptr;
    pookoo::Vec3 exit{0.0f, 0.0f, 0.0f};
    float refY = 0.0f;
    float exitY = 0.0f;
};

struct RocketBoosterHandles {
    std::vector<pookoo::Node*> nodes;
    std::vector<pookoo::Node*> flames;
    std::vector<pookoo::Vec3> exits;
    float refY = 0.0f;
    float exitY = 0.0f;
};

struct RocketHandles {
    pookoo::Vec3 base{0.0f, 15.0f, 0.0f};
    float topY = 0.0f;
    float topLocalY = 0.0f;
    pookoo::Node* root = nullptr;
    RocketStageHandles core;
    RocketStageHandles upper;
    RocketBoosterHandles boosters;
};

/**
 * Procedurally built Long Ascent 07. The object's node is the vehicle root;
 * the stage/flame handles are consumed by the flight controller.
 */
class Rocket final : public Object {
public:
    explicit Rocket(MeridianMaterials& materials);

    const RocketHandles& handles() const noexcept { return handles_; }
    RocketHandles& handles() noexcept { return handles_; }

private:
    RocketHandles handles_;
};

} // namespace game
