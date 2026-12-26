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
    // Full apsis names need a wider map than the old two-letter tags; the
    // 4:1 quad keeps the glyphs smaller on screen while staying legible.
    opts.font = "800 160px \"Helvetica Neue\", Helvetica, Arial, sans-serif";
    opts.width = 1024;
    opts.height = 256;
    opts.fill = "#ffffff";
    opts.stroke = "#061321";
    opts.strokeWidth = 11.0f;
    opts.padding = 22.0f;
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

// Top-down RP-01 silhouette used for the craft marker on the orbit map. The
// icon is drawn nose-up so a simple in-plane rotation shows the pod's attitude.
TextureAsset* podIconTexture() {
    return canvasTexture(256, 256, [](Canvas2D& c) {
        c.setLineJoin("round");
        c.setLineCap("round");

        // Struts and solar wings.
        c.setStrokeStyle("#c9efff");
        c.setLineWidth(10.0f);
        c.beginPath();
        c.moveTo(86.0f, 125.0f); c.lineTo(100.0f, 125.0f);
        c.moveTo(170.0f, 125.0f); c.lineTo(156.0f, 125.0f);
        c.stroke();
        c.setFillStyle("#12314a");
        c.setStrokeStyle("#a9e8ff");
        c.setLineWidth(7.0f);
        c.beginPath(); c.rect(14.0f, 104.0f, 72.0f, 42.0f); c.fill(); c.stroke();
        c.beginPath(); c.rect(170.0f, 104.0f, 72.0f, 42.0f); c.fill(); c.stroke();
        c.setLineWidth(4.0f);
        c.beginPath(); c.moveTo(50.0f, 104.0f); c.lineTo(50.0f, 146.0f);
        c.moveTo(206.0f, 104.0f); c.lineTo(206.0f, 146.0f);
        c.stroke();

        // Engine nozzle.
        c.setFillStyle("#9fb4c8");
        c.setStrokeStyle("#e4f5ff");
        c.setLineWidth(5.0f);
        c.beginPath();
        c.moveTo(106.0f, 174.0f); c.lineTo(150.0f, 174.0f);
        c.lineTo(162.0f, 214.0f); c.lineTo(94.0f, 214.0f);
        c.closePath(); c.fill(); c.stroke();

        // Gold-foil service module.
        c.setFillStyle("#e3b765");
        c.beginPath(); c.rect(90.0f, 106.0f, 76.0f, 68.0f); c.fill(); c.stroke();

        // Ceramic command capsule.
        c.setFillStyle("#f2fbff");
        c.setStrokeStyle("#8fdcff");
        c.setLineWidth(6.0f);
        c.beginPath();
        c.moveTo(128.0f, 20.0f);
        c.bezierCurveTo(152.0f, 46.0f, 164.0f, 74.0f, 164.0f, 108.0f);
        c.lineTo(92.0f, 108.0f);
        c.bezierCurveTo(92.0f, 74.0f, 104.0f, 46.0f, 128.0f, 20.0f);
        c.closePath(); c.fill(); c.stroke();

        // Crew windows.
        c.setFillStyle("#173a55");
        c.beginPath(); c.arc(128.0f, 72.0f, 6.5f, 0.0f, TAU); c.fill();
        c.beginPath(); c.arc(109.0f, 88.0f, 5.5f, 0.0f, TAU); c.fill();
        c.beginPath(); c.arc(147.0f, 88.0f, 5.5f, 0.0f, TAU); c.fill();
    }, true, true, "orbit-map-craft-icon");
}

// Top-down Long Ascent 07 silhouette for the Meridian launch map. Like the pod
// icon it points up, so the in-plane rotation shows the stack's attitude and
// the two boosters make the launch vehicle recognisable at map scale.
TextureAsset* launchVehicleIconTexture() {
    return canvasTexture(256, 256, [](Canvas2D& c) {
        c.setLineJoin("round");
        c.setLineCap("round");

        // Side boosters.
        c.setFillStyle("#273c4b");
        c.setStrokeStyle("#b9e6ff");
        c.setLineWidth(6.0f);
        c.beginPath(); c.rect(68.0f, 98.0f, 30.0f, 112.0f); c.fill(); c.stroke();
        c.beginPath(); c.rect(158.0f, 98.0f, 30.0f, 112.0f); c.fill(); c.stroke();
        c.beginPath();
        c.moveTo(68.0f, 98.0f); c.lineTo(83.0f, 68.0f); c.lineTo(98.0f, 98.0f);
        c.moveTo(158.0f, 98.0f); c.lineTo(173.0f, 68.0f); c.lineTo(188.0f, 98.0f);
        c.closePath(); c.fill(); c.stroke();

        // Core stage.
        c.setFillStyle("#eef8ff");
        c.beginPath(); c.rect(104.0f, 54.0f, 48.0f, 158.0f); c.fill(); c.stroke();
        c.setFillStyle("#d6a64e");
        c.beginPath(); c.rect(104.0f, 146.0f, 48.0f, 26.0f); c.fill(); c.stroke();

        // Nose cone and upper stage band.
        c.setFillStyle("#f5fbff");
        c.beginPath();
        c.moveTo(128.0f, 10.0f);
        c.lineTo(152.0f, 54.0f);
        c.lineTo(104.0f, 54.0f);
        c.closePath(); c.fill(); c.stroke();
        c.setFillStyle("#d2622c");
        c.beginPath(); c.rect(104.0f, 66.0f, 48.0f, 12.0f); c.fill(); c.stroke();

        // Engine bells.
        c.setFillStyle("#aab8c4");
        c.beginPath(); c.rect(110.0f, 212.0f, 36.0f, 22.0f); c.fill(); c.stroke();
        c.beginPath(); c.rect(72.0f, 210.0f, 22.0f, 20.0f); c.fill(); c.stroke();
        c.beginPath(); c.rect(162.0f, 210.0f, 22.0f, 20.0f); c.fill(); c.stroke();
    }, true, true, "orbit-map-launch-icon");
}

} // namespace

OrbitMap::OrbitMap(const std::string& craftName, bool launchVehicle) : Object("orbit-map") {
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
    apoMarker_ = addMarker(apoMat, "orbit-map-apo-marker");
    periMarker_ = addMarker(periMat, "orbit-map-peri-marker");

    // The craft is an attitude-aware icon rather than a glowing dot.
    TextureAsset* iconTexture = launchVehicle ? launchVehicleIconTexture() : podIconTexture();
    Material* iconMaterial = material("orbit-map-craft-icon")
        .shader("pbr")
        .color("#ffffff")
        .emissive("#ffffff")
        .emissiveIntensity(1.7f)
        .transparent(true)
        .opacity(1.0f)
        .shadows(false, false)
        .side("double")
        .baseColor(iconTexture)
        .emissiveMap(iconTexture)
        .lodBias(1.4f)
        .build();
    auto* iconGeometry = new Geometry(quadGeometry({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}));
    craftIcon_ = new Mesh(iconGeometry, iconMaterial, "orbit-map-craft-icon-mesh", false, false, true, false);
    add(craftIcon_);

    // Labels are 4:1 plates so full "APOAPSIS" / "PERIAPSIS" names fit
    // without shrinking to an unreadable size.
    auto* labelGeometry = new Geometry(quadGeometry({0.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}));
    auto addLabel = [this, labelGeometry](const std::string& name, const std::string& text,
                                           const std::string& color) {
        auto* label = new Mesh(labelGeometry, labelMaterial(name, text, color),
                               name + "-mesh", false, false, true, false);
        add(label);
        return label;
    };
    craftLabel_ = addLabel("orbit-map-craft-label", craftName, "#b9ebff");
    apoLabel_ = addLabel("orbit-map-apo-label", "APOAPSIS", "#ffd36b");
    periLabel_ = addLabel("orbit-map-peri-label", "PERIAPSIS", "#72f0c4");

    path_->visible = false;
    apoMarker_->visible = false;
    periMarker_->visible = false;
    apoLabel_->visible = false;
    periLabel_->visible = false;
    craftIcon_->visible = false;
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
    // becomes visible; this keeps the apsis markers useful before and after
    // burns.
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

    // Camera basis for screen-facing labels. Prefer the explicit view
    // direction when the app supplies one; it is the rotation the renderer
    // actually uses this frame and avoids the large-world subtraction jitter.
    Vec3 forward = camera.hasViewForward ? camera.viewForward : (camera.target - camera.position);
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
        const float labelScale = std::max(90.0f, dist * 0.022f);
        // Offset along the line away from the planet so labels clear the globe
        // instead of being depth-clipped by its limb. The 4:1 quad is wide, so
        // account for the screen-space half extent in the outward direction.
        Vec3 outward = local;
        outward.z = 0.0f;
        const float outLen = v3Len(outward);
        outward = outLen > 1.0f ? v3Scale(outward, 1.0f / outLen) : up;
        const float outRight = std::fabs(v3Dot(outward, right));
        const float outUp = std::fabs(v3Dot(outward, up));
        const float halfExtent = labelScale * (2.0f * outRight + 0.5f * outUp);
        label->position = local + v3Scale(outward, markerRadius + halfExtent + labelScale * 0.45f);
        label->scale = {labelScale, labelScale, labelScale};
        label->hasQuaternion = true;
        label->quaternion = billboard;
        label->rotation = {0.0f, 0.0f, 0.0f};
    };

    // Craft icon: a camera-facing plate rotated in screen space so its nose
    // follows the pod's current attitude.
    const float craftDist = v3Len(mapOrigin + craftLocal - camera.position);
    const float iconSize = std::max(900.0f, craftDist * 0.024f);
    craftIcon_->visible = true;
    craftIcon_->position = craftLocal;
    craftIcon_->scale = {iconSize, iconSize, iconSize};
    float noseRight = v3Dot(orbit.nose, right);
    float noseUp = v3Dot(orbit.nose, up);
    const float noseLen = std::hypot(noseRight, noseUp);
    if (noseLen > 1e-4f) {
        noseRight /= noseLen;
        noseUp /= noseLen;
    } else {
        // Nose is pointing at or away from the camera; keep a stable upright
        // icon rather than letting the rotation flip around.
        noseRight = 0.0f;
        noseUp = 1.0f;
    }
    const Quat iconSpin = quatFromAxisAngle({0.0f, 0.0f, 1.0f}, std::atan2(-noseRight, noseUp));
    craftIcon_->hasQuaternion = true;
    craftIcon_->quaternion = quatMultiply(billboard, iconSpin);
    craftIcon_->rotation = {0.0f, 0.0f, 0.0f};
    placeLabel(craftLabel_, craftLocal, true, iconSize * 0.5f);

    const float apoRadius = std::max(300.0f, v3Len(mapOrigin + apoLocal - camera.position) * 0.0042f);
    const float periRadius = std::max(300.0f, v3Len(mapOrigin + periLocal - camera.position) * 0.0042f);
    placeMarker(apoMarker_, apoLocal, showApsides);
    placeMarker(periMarker_, periLocal, showApsides);
    placeLabel(apoLabel_, apoLocal, showApsides, apoRadius);
    placeLabel(periLabel_, periLocal, showApsides, periRadius);

    // On a near-radial launch ascent the current position and apoapsis sit on
    // the same point, so their billboard plates would overlap. Slide the craft
    // label sideways until it clears the apsis label while keeping the craft
    // icon itself exactly on the trajectory.
    if (showApsides) {
        const float labelGap = craftLabel_->scale.x * 4.2f;
        const Mesh* nearLabels[] = {apoLabel_, periLabel_};
        for (const Mesh* other : nearLabels) {
            if (!other->visible) continue;
            if (v3Len(v3Sub(craftLabel_->position, other->position)) < labelGap) {
                craftLabel_->position = v3Add(craftLabel_->position, v3Scale(right, -labelGap));
                break;
            }
        }
    }
}

} // namespace game
