// Long Ascent — base class for a game scene.
//
// A GameScene owns a pookoo::Scene (the renderable world), owns the game
// Objects that populate it, and receives the engine's per-frame update call.
#pragma once

#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "game/core/camera_preset.hpp"
#include "game/core/object.hpp"
#include "pookoo/scene.hpp"

namespace game {

class GameScene {
public:
    explicit GameScene(const std::string& name);
    virtual ~GameScene();

    GameScene(const GameScene&) = delete;
    GameScene& operator=(const GameScene&) = delete;

    pookoo::Scene& scene() noexcept { return scene_; }
    const pookoo::Scene& scene() const noexcept { return scene_; }

    /** Camera framings for this scene. */
    virtual const std::vector<CameraPreset>& cameraPresets() const = 0;

    /** Per-frame scene update, wired to the engine scene automatically. */
    virtual void update(float dt, float time);

protected:
    /**
     * Constructs an Object, adds it to the engine scene root and transfers
     * ownership to the scene. The object must derive from game::Object.
     */
    template <typename T, typename... Args>
    T& createObject(Args&&... args) {
        static_assert(std::is_base_of_v<Object, T>, "GameScene objects must derive from game::Object");
        auto object = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref = *object;
        scene_.add(&ref);
        objects_.push_back(std::move(object));
        return ref;
    }

    pookoo::Scene scene_;
    std::vector<std::unique_ptr<Object>> objects_;
};

} // namespace game
