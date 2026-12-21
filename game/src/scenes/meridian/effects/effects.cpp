// Long Ascent — Meridian particle emitters (scene-level, not Objects).
#include "scenes/meridian/effects/effects.hpp"

#include <cmath>
#include <vector>

#include "pookoo/math.hpp"
#include "pookoo/scene.hpp"

namespace game {
namespace meridian {

using namespace pookoo;

namespace {

FxSystem* buildFlightSmoke(Scene* scene) {
    const int padCount = 72;
    const int trailCount = 144;
    const int count = padCount + trailCount;
    FxSystem* system = new FxSystem();
    system->name = "flight-smoke";
    system->count = count;
    system->dynamic = true;
    system->padCount = padCount;
    system->instances.assign(size_t(count) * 18, 0.0f);
    std::vector<float>& inst = system->instances;
    for (int i = 0; i < count; i++) {
        const int o = i * 18;
        inst[o + 3] = 0.0f; inst[o + 4] = 0.0f; inst[o + 5] = 0.0f;
        inst[o + 6] = i < padCount ? 0.0f : float(i - padCount) / float(trailCount);
        inst[o + 7] = 1.0f;      // lifetime, rewritten by flight
        inst[o + 8] = 1.0f;      // size start
        inst[o + 9] = 2.0f;      // size end
        inst[o + 10] = 0.0f;     // opacity: hidden until launch
        inst[o + 11] = 0.0f;
        inst[o + 12] = std::fmod(float(i) * 0.61803398875f, 1.0f);
        inst[o + 13] = 1.0f;
        inst[o + 14] = 1.0f; inst[o + 15] = 0.97f; inst[o + 16] = 0.93f;
        inst[o + 17] = 0.0f;
        inst[o + 1] = -1000.0f;
    }
    scene->fx.push_back(system);
    return system;
}

void buildSteam(Scene* scene) {
    Rng rng(7331u);
    // Low, slow deluge steam drifting across the deck and launch table.
    const Vec3 mistVents[9] = {
        {-15.0f, 3.6f, 16.0f}, {13.0f, 3.6f, 15.0f}, {-9.0f, 3.4f, 23.0f},
        {10.0f, 3.4f, 22.0f}, {0.0f, 9.0f, 9.5f}, {-18.0f, 3.6f, -8.0f},
        {17.0f, 3.6f, -9.0f}, {-6.0f, 13.0f, 11.0f}, {6.0f, 13.0f, 11.0f},
    };
    const int mistCount = 18;
    FxSystem* mist = new FxSystem();
    mist->name = "deluge-steam";
    mist->count = mistCount;
    mist->instances.assign(size_t(mistCount) * 18, 0.0f);
    std::vector<float>& md = mist->instances;
    for (int i = 0; i < mistCount; i++) {
        const Vec3& v = mistVents[int(rng() * 9.0f) % 9];
        const int o = i * 18;
        md[o] = v.x + (rng() - 0.5f) * 2.0f;
        md[o + 1] = v.y + (rng() - 0.5f) * 1.0f;
        md[o + 2] = v.z + (rng() - 0.5f) * 2.0f;
        md[o + 3] = 0.8f + rng() * 1.1f;      // wind drift in X
        md[o + 4] = 0.35f + rng() * 0.65f;    // rise
        md[o + 5] = -0.35f + rng() * 0.5f;    // slight inward drift in Z
        md[o + 6] = rng();                    // phase
        md[o + 7] = 13.0f + rng() * 10.0f;    // lifetime
        md[o + 8] = 1.5f + rng() * 1.2f;      // start size
        md[o + 9] = 4.4f + rng() * 3.4f;      // end size
        md[o + 10] = 0.13f + rng() * 0.11f;   // opacity
        md[o + 11] = (rng() - 0.5f) * 0.12f;  // spin speed
        md[o + 12] = rng();                   // seed
        md[o + 13] = 0.82f + rng() * 0.35f;   // aspect
        md[o + 14] = 1.0f; md[o + 15] = 0.97f; md[o + 16] = 0.93f; // tint
        md[o + 17] = 0.5f + rng() * 0.75f;    // turbulence (m)
    }

    // Tight, bright cold-vapour pulses venting from the booster and core interstages.
    const Vec3 vapourVents[5] = {
        {7.0f, 22.0f, 1.8f}, {-7.0f, 25.5f, 1.6f}, {0.0f, 21.5f, 2.3f},
        {-2.1f, 34.5f, 2.2f}, {2.1f, 37.0f, 2.0f},
    };
    const int vapourCount = 12;
    FxSystem* vapour = new FxSystem();
    vapour->name = "cold-vapour";
    vapour->count = vapourCount;
    vapour->instances.assign(size_t(vapourCount) * 18, 0.0f);
    std::vector<float>& vd = vapour->instances;
    for (int i = 0; i < vapourCount; i++) {
        const Vec3& v = vapourVents[int(rng() * 5.0f) % 5];
        const int o = i * 18;
        vd[o] = v.x + (rng() - 0.5f) * 0.3f;
        vd[o + 1] = v.y + (rng() - 0.5f) * 0.5f;
        vd[o + 2] = v.z;
        vd[o + 3] = 0.35f + rng() * 0.55f;
        vd[o + 4] = 0.7f + rng() * 1.1f;
        vd[o + 5] = 0.05f + rng() * 0.25f;
        vd[o + 6] = rng();
        vd[o + 7] = 3.6f + rng() * 2.6f;
        vd[o + 8] = 0.32f + rng() * 0.3f;
        vd[o + 9] = 1.5f + rng() * 1.4f;
        vd[o + 10] = 0.38f + rng() * 0.2f;
        vd[o + 11] = (rng() - 0.5f) * 0.32f;
        vd[o + 12] = rng();
        vd[o + 13] = 0.72f + rng() * 0.28f;
        vd[o + 14] = 1.0f; vd[o + 15] = 0.985f; vd[o + 16] = 0.96f;
        vd[o + 17] = 0.12f + rng() * 0.22f;
    }

    scene->fx.clear();
    scene->fx.push_back(mist);
    scene->fx.push_back(vapour);
}

} // namespace

pookoo::FxSystem* addFlightSmoke(pookoo::Scene& scene) {
    return buildFlightSmoke(&scene);
}

void addSteam(pookoo::Scene& scene) {
    buildSteam(&scene);
}

} // namespace meridian
} // namespace game
