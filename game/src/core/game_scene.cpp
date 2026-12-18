#include "game/core/game_scene.hpp"

namespace game {

GameScene::GameScene(const std::string& name) : scene_(name) {
    // The engine calls onUpdate before rendering; GameScene forwards that to
    // the virtual update so each scene owns its own simulation order.
    scene_.onUpdate = [this](float dt, float time) { update(dt, time); };
}

GameScene::~GameScene() {
    scene_.onUpdate = nullptr;
}

void GameScene::update(float dt, float time) {
    for (auto& object : objects_) {
        object->update(dt, time);
    }
}

} // namespace game
