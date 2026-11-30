// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/pkp_vr_food_mesh.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_hand_mesh.h"
#include "render/pkp_vr_tool_mesh.h"
namespace nxrt::games::pkp::vr_food_mesh {
void prepare(uint32_t item) { (void)vr_tool_mesh::food(item); }
void draw(xr::SpatialScene& scene, uint32_t item, const xr::HandView& hand, int side, spatial::Vec3 center) {
    using namespace spatial;
    const auto frame = vr_hand_mesh::frame(hand, side);
    if (!frame.valid)
        return;
    const auto right = vr_hand_mesh::direction(frame, {1, 0, 0}), up = vr_hand_mesh::direction(frame, {0, 0, 1}),
               front = vr_hand_mesh::direction(frame, {0, -1, 0});
    MeshWriter writer(scene);
    const auto mesh = vr_tool_mesh::food(item);
    if (mesh.empty()) {
        writer.rounded_box(center, right, up, .055f, .055f, .04f, .025f, {.45f, .28f, .12f});
        return;
    }
    auto point = [&](const vr_tool_mesh::Vertex& v) { return center + right * v.point[0] + up * v.point[1] + front * v.point[2]; };
    for (size_t i = 0; i + 2 < mesh.size(); i += 3) {
        const auto& a = mesh[i];
        const auto& b = mesh[i + 1];
        const auto& c = mesh[i + 2];
        writer.triangle(point(a), point(b), point(c), vec(a.color));
    }
}
} // namespace nxrt::games::pkp::vr_food_mesh
