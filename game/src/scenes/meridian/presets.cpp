// Long Ascent — Meridian camera presets.
#include "scenes/meridian/presets.hpp"

namespace game {
namespace meridian {

const std::vector<CameraPreset>& cameraPresets() {
    static const std::vector<CameraPreset> presets = {
        {"hero", "Hero", "MERIDIAN LAUNCH COMPLEX · PAD 01", "Long Ascent 07", "PRE-LAUNCH · HOLD",
         "A 91-metre heavy-lift vehicle waits on Pad 01 in clear morning light above the Nerid coast.",
         {28.0f, 4.0f, 96.0f}, {-2.0f, 40.0f, 0.0f}, 58.0f, {0.012f, 0.0045f, 0.05f}},
        {"launch", "Launch", "ENGINE SECTION · LOW ANGLE", "Nine Engines", "FLAME TRENCH · CLEAR",
         "Five core engines and four booster engines hang above the flame trench, seconds from ignition.",
         {-46.0f, 1.5f, 80.0f}, {1.0f, 39.0f, 0.0f}, 52.0f, {0.011f, 0.005f, -0.055f}},
        {"tower", "Tower", "SERVICE STRUCTURE · 114 M", "Crew Access", "SWING ARMS · CONNECTED",
         "Umbilical lines, the crew access room and floodlight banks wrap around the vehicle.",
         {24.0f, 6.5f, 48.0f}, {-9.0f, 53.0f, -1.0f}, 56.0f, {0.01f, 0.006f, 0.07f}},
        {"complex", "Complex", "MERIDIAN BASE · COASTAL RANGE", "The Launch Complex", "PAD 01 · ACTIVE",
         "The hardstand, service tower, propellant farm, water tower and integration hall in morning light.",
         {-116.0f, 48.0f, 212.0f}, {2.0f, 30.0f, -15.0f}, 39.0f, {0.018f, 0.004f, -0.045f}},
        {"coast", "Coast", "NERID COAST · BAY 01", "The Nerid Coast", "OFFSHORE · CLEAR",
         "Tidal flats, offshore islands and open water beyond the pad, seen from the shoreline.",
         {260.0f, 22.0f, -360.0f}, {20.0f, 2.0f, -900.0f}, 48.0f, {0.014f, 0.004f, 0.05f}},
    };
    return presets;
}

} // namespace meridian
} // namespace game
