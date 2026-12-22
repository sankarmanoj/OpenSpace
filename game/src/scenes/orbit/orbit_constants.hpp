// Long Ascent — Rocket Pod in Orbit tuning shared by the scene and controller.
// Internal to the orbit scene: not part of the public game headers.
#pragma once

namespace game::orbit {

// The pod starts turned just far enough to show its windows, "RP-01" label and
// both solar wings.
inline constexpr float POD_YAW_START = 0.03f;
inline constexpr float POD_YAW_RATE = 0.009f;
inline constexpr float POD_PITCH_START = 0.045f;
inline constexpr float POD_ROLL_START = -0.02f;
inline constexpr float POD_IDLE_ROLL_RATE = 0.23f;
inline constexpr float POD_IDLE_ROLL_AMPLITUDE = 0.005f;

// Earth starts over the Mediterranean and North Africa, where the satellite
// maps show coastlines, islands and broken weather rather than one cloud sheet.
inline constexpr float EARTH_TILT = 0.46f;
// The old inside-out sphere displayed the far hemisphere, so the original
// 0.57 rad constant put South America under the pod once the winding was
// fixed. This offset brings the Mediterranean and North Africa back into the
// default view and in the orbit map.
inline constexpr float EARTH_SPIN_START = 0.57f + 1.6f;
inline constexpr float EARTH_SPIN_RATE = 0.0045f;

} // namespace game::orbit
