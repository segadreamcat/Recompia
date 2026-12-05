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
constexpr float kScale = 2.72f;
struct Bounds {
    spatial::Vec3 center;
    spatial::Vec3 half;
};
Bounds bounds(uint32_t item) {
    static std::mutex mutex;
    static std::unordered_map<uint32_t, Bounds> cache;
    const std::lock_guard lock(mutex);
    if (const auto it = cache.find(item); it != cache.end())
        return it->second;
    const auto mesh = vr_tool_mesh::food(item);
    if (mesh.empty())
        return {{0, 0, 0}, {.0275f, .0275f, .02f}};
    spatial::Vec3 lo = spatial::vec(mesh.front().point), hi = lo;
    for (const auto& v : mesh) {
        lo.x = std::min(lo.x, v.point[0]);
        lo.y = std::min(lo.y, v.point[1]);
        lo.z = std::min(lo.z, v.point[2]);
        hi.x = std::max(hi.x, v.point[0]);
        hi.y = std::max(hi.y, v.point[1]);
        hi.z = std::max(hi.z, v.point[2]);
    }
    const Bounds value{(lo + hi) * .5f, (hi - lo) * .5f};
    cache.emplace(item, value);
    return value;
}
struct Axes {
    spatial::Vec3 right, up, front;
};
Axes axes(uint32_t item, const vr_hand_mesh::Frame& frame) {
    using namespace spatial;
    Vec3 right = vr_hand_mesh::direction(frame, {1, 0, 0});
    if (item == 2035) {
        // The carrot model's long axis is +Y. Lay it along the fingers, on the palm.
        const Vec3 up = norm(vr_hand_mesh::direction(frame, {0, 1, 0}));
        return {norm(right), up, norm(cross(right, up))};
    }
    // Fruit stems remain gravity-up even when the controller grip is rolled.
    right.y = 0;
    if (length(right) < .1f)
        right = {1, 0, 0};
    right = norm(right);
    return {right, {0, 1, 0}, norm(cross(right, {0, 1, 0}))};
}
} // namespace
spatial::Vec3 held_point(uint32_t item, const xr::HandView& hand, int side) {
    const auto frame = vr_hand_mesh::frame(hand, side);
    const auto b = bounds(item);
    const auto a = axes(item, frame);
    const auto normal = spatial::norm(vr_hand_mesh::direction(frame, {0, 0, 1}));
    // Project the oriented bounds onto the palm normal, so changing size or hold
    // orientation never leaves half the produce embedded in the hand.
    const float support = (std::fabs(spatial::dot(a.right, normal)) * b.half.x + std::fabs(spatial::dot(a.up, normal)) * b.half.y +
                           std::fabs(spatial::dot(a.front, normal)) * b.half.z) *
                          kScale;
    return vr_hand_mesh::point(frame, {0, .34f, .10f}) + normal * (.008f + support);
}
void prepare(uint32_t item) { (void)vr_tool_mesh::food(item); }
float extent(uint32_t item, const xr::HandView& hand, int side, spatial::Vec3 axis) {
    const auto a = axes(item, vr_hand_mesh::frame(hand, side));
    const auto b = bounds(item);
    return (std::fabs(spatial::dot(a.right, axis)) * b.half.x + std::fabs(spatial::dot(a.up, axis)) * b.half.y +
            std::fabs(spatial::dot(a.front, axis)) * b.half.z) *
           kScale;
}
void draw(xr::SpatialScene& scene, uint32_t item, const xr::HandView& hand, int side, spatial::Vec3 center) {
    using namespace spatial;
    const auto frame = vr_hand_mesh::frame(hand, side);
    if (!frame.valid)
        return;
    const auto a = axes(item, frame);
    const auto right = a.right, up = a.up, front = a.front;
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
