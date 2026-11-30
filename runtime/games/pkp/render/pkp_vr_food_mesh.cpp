// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/pkp_vr_food_mesh.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_hand_mesh.h"
#include "render/pkp_vr_tool_mesh.h"
#include <algorithm>
#include <mutex>
#include <unordered_map>
namespace nxrt::games::pkp::vr_food_mesh {
namespace {
constexpr float kScale = 1.6f;
struct Bounds {
    spatial::Vec3 center;
    float height;
};
Bounds bounds(uint32_t item) {
    static std::mutex mutex;
    static std::unordered_map<uint32_t, Bounds> cache;
    const std::lock_guard lock(mutex);
    if (const auto it = cache.find(item); it != cache.end())
        return it->second;
    const auto mesh = vr_tool_mesh::food(item);
    if (mesh.empty())
        return {{0, 0, 0}, .055f};
    spatial::Vec3 lo = spatial::vec(mesh.front().point), hi = lo;
    for (const auto& v : mesh) {
        lo.x = std::min(lo.x, v.point[0]);
        lo.y = std::min(lo.y, v.point[1]);
        lo.z = std::min(lo.z, v.point[2]);
        hi.x = std::max(hi.x, v.point[0]);
        hi.y = std::max(hi.y, v.point[1]);
        hi.z = std::max(hi.z, v.point[2]);
    }
    const Bounds value{(lo + hi) * .5f, hi.y - lo.y};
    cache.emplace(item, value);
    return value;
}
} // namespace
spatial::Vec3 held_point(uint32_t item, const xr::HandView& hand, int side) {
    const auto frame = vr_hand_mesh::frame(hand, side);
    const auto b = bounds(item);
    // Seat the underside on the inner palm; keep the item's full height above it.
    return vr_hand_mesh::point(frame, {0, .34f, .10f}) + vr_hand_mesh::direction(frame, {0, 0, 1}) * (.008f + b.height * kScale * .5f);
}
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
        writer.rounded_box(center, right, up, .055f * kScale, .055f * kScale, .04f * kScale, .025f * kScale, {.45f, .28f, .12f});
        return;
    }
    const auto b = bounds(item);
    auto point = [&](const vr_tool_mesh::Vertex& v) {
        return center + (right * (v.point[0] - b.center.x) + up * (v.point[1] - b.center.y) + front * (v.point[2] - b.center.z)) * kScale;
    };
    for (size_t i = 0; i + 2 < mesh.size(); i += 3) {
        const auto& a = mesh[i];
        const auto& b = mesh[i + 1];
        const auto& c = mesh[i + 2];
        writer.triangle(point(a), point(b), point(c), vec(a.color));
    }
}
} // namespace nxrt::games::pkp::vr_food_mesh
