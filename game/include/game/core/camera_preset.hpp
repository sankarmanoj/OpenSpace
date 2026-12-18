// Long Ascent — camera framing description shared by every game scene.
#pragma once

#include <string>

#include "pookoo/math.hpp"

namespace game {

struct CameraPreset {
    std::string id;
    std::string label;
    std::string kicker;
    std::string title;
    std::string badge;
    std::string subtitle;
    pookoo::Vec3 position{0.0f, 0.0f, 0.0f};
    pookoo::Vec3 target{0.0f, 0.0f, 0.0f};
    float fovY = 42.0f;
    pookoo::Vec3 drift{0.012f, 0.0045f, 0.05f};
};

} // namespace game
