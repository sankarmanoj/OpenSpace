// Long Ascent — internal access to the Meridian camera framings.
#pragma once

#include <vector>

#include "game/core/camera_preset.hpp"

namespace game {
namespace meridian {

/** The five Meridian camera presets (hero, launch, tower, complex, coast). */
const std::vector<CameraPreset>& cameraPresets();

} // namespace meridian
} // namespace game
