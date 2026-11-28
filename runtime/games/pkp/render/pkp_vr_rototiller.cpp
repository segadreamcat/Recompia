// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/pkp_vr_rototiller.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_tool_mesh.h"
#include <cmath>
namespace nxrt::games::pkp::vr_rototiller {
void draw(xr::SpatialScene& scene, spatial::Vec3 origin, spatial::Vec3 side, spatial::Vec3 fingers, spatial::Vec3 palm, int hand,
          float grow) {
    using namespace spatial;
    MeshWriter writer(scene);
    const float scale = grow * 1.5f;
    auto at = [&](const float* p) { return origin + (side * p[0] + fingers * p[1] + palm * p[2]) * scale; };
    const auto mesh = vr_tool_mesh::rototiller(hand);
    for (size_t i = 0; i + 2 < mesh.size(); i += 3)
        writer.triangle(at(mesh[i].point), at(mesh[i + 1].point), at(mesh[i + 2].point), vec(mesh[i].color));
    // Close the extracted wrist and join it to the player's morph with a brown cuff.
    for (int i = 0; i < 16; ++i) {
        const float a = i * 6.2831853f / 16, b = (i + 1) * 6.2831853f / 16;
        auto ring = [&](float angle, float y, float radius) {
            return origin + (fingers * y + (side * std::cos(angle) + palm * std::sin(angle)) * radius) * scale;
        };
        writer.triangle(ring(a, -.15f, .22f), ring(b, -.15f, .22f), ring(b, .15f, .36f), {.105f, .075f, .064f});
        writer.triangle(ring(a, -.15f, .22f), ring(b, .15f, .36f), ring(a, .15f, .36f), {.105f, .075f, .064f});
        writer.triangle(origin - fingers * (.15f * scale), ring(b, -.15f, .22f), ring(a, -.15f, .22f), {.105f, .075f, .064f});
    }
}
} // namespace nxrt::games::pkp::vr_rototiller
