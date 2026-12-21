#include "game/objects/orbit_map/orbit_map.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "game/scenes/orbit/orbit_display.hpp"
#include "pookoo/geometry.hpp"
#include "pookoo/material.hpp"
#include "pookoo/math.hpp"
#include "pookoo/scene.hpp"

namespace game {
namespace {

using namespace pookoo;

Quat quatFromBasis(const Vec3& x, const Vec3& y, const Vec3& z) {
    // Rotation matrix with x/y/z as its columns, converted to a quaternion.
    const float r00 = x.x, r01 = y.x, r02 = z.x;
    const float r10 = x.y, r11 = y.y, r12 = z.y;
    const float r20 = x.z, r21 = y.z, r22 = z.z;
    Quat q;
    const float trace = r00 + r11 + r22;
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (r21 - r12) / s;
        q.y = (r02 - r20) / s;
        q.z = (r10 - r01) / s;
    } else if (r00 > r11 && r00 > r22) {
        const float s = std::sqrt(std::max(0.0f, 1.0f + r00 - r11 - r22)) * 2.0f;
        q.w = (r21 - r12) / s;
        q.x = 0.25f * s;
        q.y = (r01 + r10) / s;
        q.z = (r02 + r20) / s;
    } else if (r11 > r22) {
        const float s = std::sqrt(std::max(0.0f, 1.0f + r11 - r00 - r22)) * 2.0f;
        q.w = (r02 - r20) / s;
        q.x = (r01 + r10) / s;
        q.y = 0.25f * s;
        q.z = (r12 + r21) / s;
    } else {
        const float s = std::sqrt(std::max(0.0f, 1.0f + r22 - r00 - r11)) * 2.0f;
        q.w = (r10 - r01) / s;
        q.x = (r02 + r20) / s;
        q.y = (r12 + r21) / s;
        q.z = 0.25f * s;
    }
    return quatNormalize(q);
}

TextureAsset* labelTexture(const std::string& text) {
    TextDecalOptions opts;
    opts.font = "800 190px \"Helvetica Neue\", Helvetica, Arial, sans-serif";
    opts.width = 512;
    opts.height = 256;
    opts.fill = "#ffffff";
    opts.stroke = "#061321";
    opts.strokeWidth = 14.0f;
    opts.padding = 18.0f;
    return textDecal(text, opts);
}

Material* labelMaterial(const std::string& name, const std::string& text, const std::string& color) {
    TextureAsset* texture = labelTexture(text);
    return material(name)
        .shader("pbr")
        .color("#ffffff")
        .emissive(color)
        .emissiveIntensity(2.4f)
        .transparent(true)
        .opacity(1.0f)
        .shadows(false, false)
        .side("double")
        .baseColor(texture)
        .emissiveMap(texture)
        .lodBias(1.6f)
        .build();
}

} // namespace

OrbitMap::OrbitMap() : Object("orbit-map") {
    visible = false;

    Material* pathMaterial = material("orbit-map-path")
        .shader("pbr")
        .color("#bfe9ff")
        .emissive("#4eaeff")
        .emissiveIntensity(2.2f)
        .transparent(true)
        .opacity(0.78f)
        .shadows(false, false)
        .side("double")
        .build();

    // A unit circle in the orbital plane; sync() scales and offsets this into
    // the current ellipse around the planet focus.
    std::vector<Vec3> ring;
    constexpr int ringSegments = 256;
    ring.reserve(size_t(ringSegments) + 1);
    for (int i = 0; i <= ringSegments; i++) {
        const float a = float(i) / float(ringSegments) * TAU;
        ring.push_back({std::cos(a), std::sin(a), 0.0f});
    }
    auto* pathGeometry = new Geometry(tubeGeometry(ring, 0.0034f, 6, true));
    path_ = new Mesh(pathGeometry, pathMaterial, "orbit-map-path-mesh", false, false, true, false);
    add(path_);

    auto markerMaterial = [](const std::string& name, const std::string& color) {
        return material(name)
            .shader("pbr")
            .color("#ffffff")
            .emissive(color)
            .emissiveIntensity(5.5f)
            .shadows(false, false)
            .build();
    };
    Material* craftMat = markerMaterial("orbit-map-craft", "#b9ebff");
    Material* apoMat = markerMaterial("orbit-map-apo", "#ffd36b");
    Material* periMat = markerMaterial("orbit-map-peri", "#72f0c4");

    auto* markerGeometry = new Geometry(sphereGeometry(1.0f, 24, 16));
    auto addMarker = [this, markerGeometry](Material* material, const std::string& name) {
        auto* marker = new Mesh(markerGeometry, material, name, false, false, true, false);
        add(marker);
        return marker;
    };
    craftMarker_ = addMarker(craftMat, "orbit-map-craft-marker");
    apoMarker_ = addMarker(apoMat, "orbit-map-apo-marker");
    periMarker_ = addMarker(periMat, "orbit-map-peri-marker");

    auto* labelGeometry = new Geometry(quadGeometry({0.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}));
    auto addLabel = [this, labelGeometry](const std::string& name, const std::string& text,
                                           const std::string& color) {
        auto* label = new Mesh(labelGeometry, labelMaterial(name, text, color),
                               name + "-mesh", false, false, true, false);
        add(label);
        return label;
    };
    craftLabel_ = addLabel("orbit-map-craft-label", "RP-01", "#b9ebff");
    apoLabel_ = addLabel("orbit-map-apo-label", "Ap", "#ffd36b");
    periLabel_ = addLabel("orbit-map-peri-label", "Pe", "#72f0c4");

    path_->visible = false;
    apoMarker_->visible = false;
    periMarker_->visible = false;
    apoLabel_->visible = false;
    periLabel_->visible = false;
    craftMarker_->visible = false;
    craftLabel_->visible = false;
}

void OrbitMap::sync(const OrbitDisplay& orbit, const PerspectiveCamera& camera) {
    const bool showOrbit = orbit.bound && orbit.semiMajor > 1.0f;
    path_->visible = showOrbit;

    const float e = clampf(orbit.eccentricity, 0.0f, 0.995f);
    const float a = std::max(orbit.semiMajor, 1.0f);
    const float b = a * std::sqrt(std::max(0.0f, 1.0f - e * e));
    // For a truly circular orbit the periapsis direction is undefined and the
    // eccentricity angle is noisy. Blend toward a stable prograde/retrograde
    // placement for near-circular orbits, then settle on the true apsis as it
    // becomes visible; this keeps Ap/Pe markers useful before and after burns.
    const float blend = smoothstepf(0.0005f, 0.004f, e);
    const float alpha = lerpf(PI * 0.5f, orbit.periapsisAngle, blend);
    const Vec3 periapsisDir{std::sin(alpha), std::cos(alpha), 0.0f};

    if (showOrbit) {
        // Focus at the map origin. In the periapsis frame the ellipse centre
        // sits a*e behind the focus; scaling a unit circle by (a, b) and
        // rotating local +X onto the periapsis direction gives the full orbit.
        path_->position = v3Scale(periapsisDir, -a * e);
        path_->rotation = {0.0f, 0.0f, PI * 0.5f - alpha};
        path_->scale = {a, b, 1.0f};
    }

    // Camera basis for screen-facing labels. Compute it from the camera pose
    // the renderer will actually use this frame.
    Vec3 forward = camera.target - camera.position;
    forward = v3Len(forward) > 1e-4f ? v3Normalize(forward) : Vec3{0.0f, 0.0f, -1.0f};
    Vec3 right = v3Cross(forward, camera.up);
    if (v3Len(right) < 1e-4f) right = camera.right;
    right = v3Normalize(right);
    const Vec3 up = v3Cross(right, forward);
    const Quat billboard = quatFromBasis(right, up, v3Scale(forward, -1.0f));
    const Vec3 mapOrigin = position;

    const float craftWorldY = orbit.radius;
    const Vec3 craftLocal{0.0f, craftWorldY, 0.0f};
    const bool showApsides = showOrbit;
    const Vec3 apoLocal = v3Scale(periapsisDir, -orbit.apoapsisRadius);
    const Vec3 periLocal = v3Scale(periapsisDir, orbit.periapsisRadius);

    auto placeMarker = [&](Mesh* marker, const Vec3& local, bool show) {
        marker->visible = show;
        if (!show) return;
        const float dist = v3Len(mapOrigin + local - camera.position);
        const float radius = std::max(300.0f, dist * 0.0042f);
        marker->position = local;
        marker->scale = {radius, radius, radius};
        marker->hasQuaternion = false;
        marker->rotation = {0.0f, 0.0f, 0.0f};
    };
    auto placeLabel = [&](Mesh* label, const Vec3& local, bool show, float markerRadius) {
        label->visible = show;
        if (!show) return;
        const float dist = v3Len(mapOrigin + local - camera.position);
        const float labelScale = std::max(110.0f, dist * 0.032f);
        // Offset along the line away from the planet so labels clear the globe
        // instead of being depth-clipped by its limb (the quad is 2:1, so use a
        // margin larger than half its diagonal).
        Vec3 outward = local;
        outward.z = 0.0f;
        const float outLen = v3Len(outward);
        outward = outLen > 1.0f ? v3Scale(outward, 1.0f / outLen) : up;
        label->position = local + v3Scale(outward, markerRadius + labelScale * 1.25f);
        label->scale = {labelScale, labelScale, labelScale};
        label->hasQuaternion = true;
        label->quaternion = billboard;
        label->rotation = {0.0f, 0.0f, 0.0f};
    };

    const float craftMarkerRadius = std::max(300.0f, v3Len(mapOrigin + craftLocal - camera.position) * 0.0042f);
    placeMarker(craftMarker_, craftLocal, true);
    placeLabel(craftLabel_, craftLocal, true, craftMarkerRadius);

    const float apoRadius = std::max(300.0f, v3Len(mapOrigin + apoLocal - camera.position) * 0.0042f);
    const float periRadius = std::max(300.0f, v3Len(mapOrigin + periLocal - camera.position) * 0.0042f);
    placeMarker(apoMarker_, apoLocal, showApsides);
    placeMarker(periMarker_, periLocal, showApsides);
    placeLabel(apoLabel_, apoLocal, showApsides, apoRadius);
    placeLabel(periLabel_, periLocal, showApsides, periRadius);
}

} // namespace game
