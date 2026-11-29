// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/pkp_vr_camera_model.h"
#include "nxrt/spatial_mesh.h"
namespace nxrt::games::pkp::vr_camera_model {
using namespace spatial;
void draw(xr::SpatialScene& scene, const RigidPose& p, int hand, float scale, bool miniature) {
    MeshWriter mesh(scene);
    auto box = [&](Vec3 c, Vec3 right, Vec3 up, float w, float h, float d, float radius, Vec3 color) {
        if (!miniature) {
            mesh.rounded_box(c, right, up, w * scale, h * scale, d * scale, radius * scale, color);
            return;
        }
        const Vec3 normal = cross(right, up), front = normal * (d * .5f * scale);
        mesh.quad(c + front, right, up, w * scale, h * scale, color);
        mesh.quad(c - front, right * (-1), up, w * scale, h * scale, color * .7f);
        mesh.quad(c + right * (w * .5f * scale), normal * (-1), up, d * scale, h * scale, color * .8f);
        mesh.quad(c - right * (w * .5f * scale), normal, up, d * scale, h * scale, color * .8f);
    };
    auto at = [&](float x, float y, float z) { return p.origin + p.right * (x * scale) + p.up * (y * scale) + p.normal * (z * scale); };
    box(p.origin, p.right, p.up, .43f, .25f, .045f, .018f, {.025f, .035f, .045f});
    const float side = hand ? .185f : -.185f;
    box(at(side, 0, 0), p.right, p.up, .09f, .28f, .075f, .035f, {.70f, .018f, .025f});
    box(at(side, .09f, .040f), p.right, p.up, .085f, .008f, .002f, .003f, {.9f, .66f, .08f});
    box(at(side, .145f, 0), p.right, p.up, .04f, .014f, .035f, .006f, {.03f, .035f, .04f});
    const Vec3 screen = at(-side * .12f, 0, .025f);
    box(screen, p.right, p.up, .325f, .197f, .006f, .012f, {.1f, .25f, .28f});
    if (!miniature)
        mesh.quad(screen + p.normal * (.004f * scale), p.right, p.up, .31f * scale, .174375f * scale, {1, 1, 1}, 1);
    // The forward barrel is on the opposite side of the rear live display.
    auto barrel = [&](float z, float radius, float depth, Vec3 color) {
        const int n = miniature ? 8 : 24;
        const Vec3 center = at(0, 0, z);
        for (int i = 0; i < n; ++i) {
            const float a = i * 6.2831853f / n, b = (i + 1) * 6.2831853f / n;
            const Vec3 u = (p.right * std::cos(a) + p.up * std::sin(a)) * (radius * scale),
                       v = (p.right * std::cos(b) + p.up * std::sin(b)) * (radius * scale);
            const Vec3 back = p.normal * (depth * .5f * scale), front = back * (-1);
            mesh.triangle(center + front, center + u + front, center + v + front, color * .65f);
            mesh.triangle(center + u + back, center + u + front, center + v + front, color);
            mesh.triangle(center + u + back, center + v + front, center + v + back, color * .8f);
        }
    };
    barrel(-.055f, .078f, .07f, {.68f, .015f, .025f});
    barrel(-.10f, .083f, .022f, {.025f, .035f, .04f});
    barrel(-.114f, .066f, .006f, {.06f, .20f, .25f});
    box(at(0, .112f, -.024f), p.right, p.up, .28f, .005f, .001f, .002f, {.2f, .8f, .85f});
}
} // namespace nxrt::games::pkp::vr_camera_model
