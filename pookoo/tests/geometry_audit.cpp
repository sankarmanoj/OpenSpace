// Regression guard for triangles whose winding disagrees with their vertex
// normals. Front-face culling then removes the near side of every cylinder,
// sphere and lathe in the scene, which reads as a hollow or transparent vehicle.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "pookoo/geometry.hpp"

using namespace pookoo;

static bool audit(const char* name, const Geometry& geo) {
    const auto& P = geo.positions;
    const auto& N = geo.normals;
    const auto& I = geo.indices;
    int aligned = 0, reversed = 0;
    for (size_t t = 0; t + 2 < I.size(); t += 3) {
        const size_t ia = size_t(I[t]) * 3, ib = size_t(I[t + 1]) * 3, ic = size_t(I[t + 2]) * 3;
        const float e1[3] = {P[ib] - P[ia], P[ib + 1] - P[ia + 1], P[ib + 2] - P[ia + 2]};
        const float e2[3] = {P[ic] - P[ia], P[ic + 1] - P[ia + 1], P[ic + 2] - P[ia + 2]};
        const float cross[3] = {
            e1[1] * e2[2] - e1[2] * e2[1],
            e1[2] * e2[0] - e1[0] * e2[2],
            e1[0] * e2[1] - e1[1] * e2[0],
        };
        const float n[3] = {
            N[ia] + N[ib] + N[ic],
            N[ia + 1] + N[ib + 1] + N[ic + 1],
            N[ia + 2] + N[ib + 2] + N[ic + 2],
        };
        const float dot = cross[0] * n[0] + cross[1] * n[1] + cross[2] * n[2];
        if (dot >= 0.0f) aligned++; else reversed++;
    }
    const bool ok = reversed == 0;
    std::printf("%s %-18s %d aligned, %d reversed\n", ok ? "ok  " : "FAIL", name, aligned, reversed);
    return ok;
}

// The sphere generator writes its profile top-to-bottom so the texture V
// coordinate is north-to-south. That profile order is the opposite of the
// bottom-to-top lathe convention, so the finished sphere must be inverted to
// face outward. This check guards both the winding and the normals.
static bool outwardSphere(const char* name, const Geometry& geo) {
    const auto& P = geo.positions;
    const auto& I = geo.indices;
    int outward = 0, inward = 0;
    for (size_t t = 0; t + 2 < I.size(); t += 3) {
        const size_t ia = size_t(I[t]) * 3, ib = size_t(I[t + 1]) * 3, ic = size_t(I[t + 2]) * 3;
        const float e1[3] = {P[ib] - P[ia], P[ib + 1] - P[ia + 1], P[ib + 2] - P[ia + 2]};
        const float e2[3] = {P[ic] - P[ia], P[ic + 1] - P[ia + 1], P[ic + 2] - P[ia + 2]};
        const float cross[3] = {
            e1[1] * e2[2] - e1[2] * e2[1],
            e1[2] * e2[0] - e1[0] * e2[2],
            e1[0] * e2[1] - e1[1] * e2[0],
        };
        const float area = std::sqrt(cross[0] * cross[0] + cross[1] * cross[1] + cross[2] * cross[2]);
        if (area < 1e-9f) continue; // pole fan triangles
        const float centroid[3] = {(P[ia] + P[ib] + P[ic]) / 3.0f,
                                   (P[ia + 1] + P[ib + 1] + P[ic + 1]) / 3.0f,
                                   (P[ia + 2] + P[ib + 2] + P[ic + 2]) / 3.0f};
        const float dot = cross[0] * centroid[0] + cross[1] * centroid[1] + cross[2] * centroid[2];
        if (dot > 0.0f) outward++; else inward++;
    }
    const bool ok = inward == 0;
    std::printf("%s %-18s %d outward, %d inward\n", ok ? "ok  " : "FAIL", name, outward, inward);
    return ok;
}

int main() {
    bool ok = true;
    ok &= audit("box", boxGeometry(2, 2, 2));
    ok &= audit("quad", quadGeometry({0, 0, 0}, {2, 0, 0}, {0, 2, 0}));
    ok &= audit("plane", planeGeometry(12, 12, 2, 2));
    ok &= audit("cylinder", cylinderGeometry(1, 1, 4, 24));
    ok &= audit("cone", cylinderGeometry(1, 0.4f, 4, 24));
    ok &= audit("sphere", sphereGeometry(1, 24, 12));
    ok &= outwardSphere("sphere outward", sphereGeometry(1, 24, 12));
    ok &= audit("lathe outer", latheGeometry({{2, 0}, {2, 5}}, 24));
    ok &= audit("lathe taper", latheGeometry({{1, 0}, {2, 3}, {0.4f, 6}}, 24));
    ok &= audit("lathe inner", latheGeometry({{2, 5}, {2, 0}, {1.5f, -1}}, 24));
    ok &= audit("curved decal", curvedDecalGeometry(2.4f, 1.0f, 1.2f, 0.0f, 2.4f));
    ok &= audit("tube", tubeGeometry({{0, 0, 0}, {0, 4, 0}, {1, 5, 0}}, 0.2f, 10));
    if (!ok) {
        std::fprintf(stderr, "\nGeometry winding audit failed.\n");
        return 1;
    }
    std::printf("\nAll geometry winding audits passed.\n");
    return 0;
}
