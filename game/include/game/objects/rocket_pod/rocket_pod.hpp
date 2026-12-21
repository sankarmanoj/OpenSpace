// Long Ascent — the free-flying RP-01 rocket pod of the low-orbit scene.
#pragma once

#include "game/core/object.hpp"

namespace game {

/**
 * Procedurally built crewed rocket pod: ceramic command capsule, gold-foil
 * service module, solar wings and a single vacuum engine. The object node is
 * the pod root; its children include the engine flame and navigation strobe.
 */
class RocketPod final : public Object {
public:
    RocketPod();

    /** Additive vacuum plume node, hidden until the controller opens the throttle. */
    pookoo::Node* engineFlame() const noexcept { return engineFlame_; }

    /** Emissive strobe material pulsed by update(). */
    pookoo::Material* beaconMaterial() const noexcept { return beaconMaterial_; }

    /** Pulses the navigation strobe. */
    void update(float dt, float time) override;

private:
    pookoo::Node* engineFlame_ = nullptr;
    pookoo::Material* beaconMaterial_ = nullptr;
};

} // namespace game
