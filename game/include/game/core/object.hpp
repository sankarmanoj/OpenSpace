// Long Ascent — generic game object base.
//
// Every game-domain scene entity inherits from Object, which is itself a
// pookoo scene node (transform, visibility, hierarchy).  The engine remains
// unaware of game object types; game systems address them through Object*.
#pragma once

#include "pookoo/scene.hpp"

namespace game {

class Object : public pookoo::Node {
public:
    explicit Object(const std::string& name = "object");
    ~Object() override = default;

    Object(const Object&) = delete;
    Object& operator=(const Object&) = delete;

    /** Per-frame game update. Called by the owning GameScene. */
    virtual void update(float dt, float time);
};

} // namespace game
