#include "game/core/object.hpp"

namespace game {

Object::Object(const std::string& name) : pookoo::Node(name) {}

void Object::update(float dt, float time) {
    (void)dt;
    (void)time;
}

} // namespace game
