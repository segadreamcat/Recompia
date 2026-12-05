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
constexpr float kScale = 3.536f;
struct Bounds {
    spatial::Vec3 center;
    spatial::Vec3 half;
    float palm_support = 0;
};
Bounds bounds(uint32_t item) {
    static std::mutex mutex;
    static std::unordered_map<uint32_t, Bounds> cache;
    const std::lock_guard lock(mutex);
    if (const auto it = cache.find(item); it != cache.end())
        return it->second;
    const auto mesh = vr_tool_mesh::food(item);
    if (mesh.empty())
        return {{0, 0, 0}, {.0275f, .0275f, .02f}, .0275f};
    spatial::Vec3 lo = spatial::vec(mesh.front().point), hi = lo;
    for (const auto& v : mesh) {
        lo.x = std::min(lo.x, v.point[0]);
        lo.y = std::min(lo.y, v.point[1]);
        lo.z = std::min(lo.z, v.point[2]);
        hi.x = std::max(hi.x, v.point[0]);
        hi.y = std::max(hi.y, v.point[1]);
        hi.z = std::max(hi.z, v.point[2]);
    }
    Bounds value{(lo + hi) * .5f, (hi - lo) * .5f};
    // Intersect the model through its centre along the palm normal. Corners of
    // an enclosing box do not describe the contact surface of curved produce.
    const bool carrot = item == 2035;
    const int axis = carrot ? 2 : 1, across = carrot ? 1 : 2;
    const float center[] = {value.center.x, value.center.y, value.center.z};
    const float half[] = {value.half.x, value.half.y, value.half.z};
    float bottom = 1e30f;
    for (size_t i = 0; i + 2 < mesh.size(); i += 3) {
        const auto *a = mesh[i].point, *b = mesh[i + 1].point, *c = mesh[i + 2].point;
        const float bx = b[0] - a[0], by = b[across] - a[across], cx = c[0] - a[0], cy = c[across] - a[across];
        const float det = bx * cy - by * cx;
        if (std::fabs(det) < 1e-12f) continue;
        const float x = center[0] - a[0], y = center[across] - a[across];
        const float u = (x * cy - y * cx) / det, v = (bx * y - by * x) / det;
        if (u >= -.0001f && v >= -.0001f && u + v <= 1.0001f)
            bottom = std::min(bottom, a[axis] + u * (b[axis] - a[axis]) + v * (c[axis] - a[axis]));
    }
    value.palm_support = bottom < 1e30f ? std::clamp(center[axis] - bottom, 0.f, half[axis]) : half[axis];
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
    // Held fruit turns with the wrist, with its underside seated in the palm.
    // Keeping it gravity-up made a rolled hand carry it off to the side.
    right = norm(right);
    const Vec3 up = norm(vr_hand_mesh::direction(frame, {0, 0, 1}));
    return {right, up, norm(cross(right, up))};
}
} // namespace
spatial::Vec3 held_point(uint32_t item, const xr::HandView& hand, int side) {
    const auto frame = vr_hand_mesh::frame(hand, side);
    const auto b = bounds(item);
    const auto normal = spatial::norm(vr_hand_mesh::direction(frame, {0, 0, 1}));
    // The glove's inner surface is at local Z=.11 at this palm position.
    // A slight overlap makes contact visible without sinking the food's body.
    return vr_hand_mesh::point(frame, {0, .34f, .11f}) + normal * (b.palm_support * kScale - .002f);
}
void prepare(uint32_t item) { (void)vr_tool_mesh::food(item); }
float extent(uint32_t item, const xr::HandView& hand, int side, spatial::Vec3 axis) {
    const auto a = axes(item, vr_hand_mesh::frame(hand, side));
    const auto b = bounds(item);
    return (std::fabs(spatial::dot(a.right, axis)) * b.half.x + std::fabs(spatial::dot(a.up, axis)) * b.half.y +
            std::fabs(spatial::dot(a.front, axis)) * b.half.z) *
           kScale;
}
void draw(xr::SpatialScene& scene, uint32_t item, const xr::HandView& hand, int side, spatial::Vec3 center, bool bitten) {
    using namespace spatial;
    const auto frame = vr_hand_mesh::frame(hand, side);
    if (!frame.valid)
        return;
    const auto a = axes(item, frame);
    const auto right = a.right, up = a.up, front = a.front;
    MeshWriter writer(scene);
    const auto mesh = vr_tool_mesh::food(item);
    if (mesh.empty()) {
        const float remaining = bitten ? .68f : 1.f;
        writer.rounded_box(center - right * ((1 - remaining) * .0275f * kScale), right, up, .055f * kScale * remaining, .055f * kScale,
                           .04f * kScale, .015f * kScale, {.45f, .28f, .12f});
        if (bitten)
            writer.quad(center + right * (.0275f * kScale * (2 * remaining - 1)), front, up, .035f * kScale, .045f * kScale,
                        {.96f, .84f, .57f});
        return;
    }
    const auto b = bounds(item);
    auto point = [&](const vr_tool_mesh::Vertex& v) {
        return center + (right * (v.point[0] - b.center.x) + up * (v.point[1] - b.center.y) + front * (v.point[2] - b.center.z)) * kScale;
    };
    // Clip a bite from the upper side and seal the exposed flesh. This changes
    // only the confirmed consumed prop, never the authoritative inventory.
    const Vec3 bite_normal = norm(right + up * .55f);
    const float support = (b.half.x + .55f * b.half.y) * kScale / std::sqrt(1.f + .55f * .55f);
    const Vec3 cut = center + bite_normal * (support * .30f);
    auto distance = [&](Vec3 p) { return dot(p - cut, bite_normal); };
    for (size_t i = 0; i + 2 < mesh.size(); i += 3) {
        const Vec3 tri[] = {point(mesh[i]), point(mesh[i + 1]), point(mesh[i + 2])};
        if (!bitten) {
            writer.triangle(tri[0], tri[1], tri[2], vec(mesh[i].color));
            continue;
        }
        Vec3 polygon[4], edge[2];
        int count = 0, edges = 0;
        for (int j = 0; j < 3; ++j) {
            const Vec3 a = tri[j], next = tri[(j + 1) % 3];
            const float da = distance(a), db = distance(next);
            if (da <= 0)
                polygon[count++] = a;
            if ((da <= 0) != (db <= 0)) {
                const Vec3 p = a + (next - a) * (da / (da - db));
                polygon[count++] = p;
                if (edges < 2)
                    edge[edges++] = p;
            }
        }
        for (int j = 1; j + 1 < count; ++j)
            writer.triangle(polygon[0], polygon[j], polygon[j + 1], vec(mesh[i].color));
        if (edges == 2)
            writer.triangle(cut, edge[0], edge[1], {.96f, .84f, .57f});
    }
}
void splat(xr::SpatialScene& scene, uint32_t item, spatial::Vec3 center, spatial::Vec3 normal, float seconds) {
    using namespace spatial;
    if (seconds < 0 || seconds >= .8f) return;
    Vec3 color{.78f, .38f, .08f};
    const auto source = vr_tool_mesh::food(item);
    if (!source.empty()) {
        color = {};
        for (const auto& v : source) color = color + vec(v.color);
        color = color * (1.f / static_cast<float>(source.size()));
    }
    const Vec3 right = norm(cross(normal, std::fabs(normal.y) > .8f ? Vec3{0, 0, 1} : Vec3{0, 1, 0})), up = cross(normal, right);
    const float fade = std::clamp((.8f - seconds) / .2f, 0.f, 1.f);
    const float radius = (.065f + .11f * std::min(seconds / .18f, 1.f)) * fade;
    center = center + normal * .004f;
    MeshWriter mesh(scene);
    for (int i = 0; i < 32; ++i) {
        const float a = i * .19634954f, b = (i + 1) * .19634954f;
        const float ra = radius * (1 + .18f * std::sin(a * 7)), rb = radius * (1 + .18f * std::sin(b * 7));
        mesh.triangle(center, center + (right * std::cos(a) + up * std::sin(a)) * ra,
                      center + (right * std::cos(b) + up * std::sin(b)) * rb, color);
    }
    for (int i = 0; i < 9; ++i) {
        const float a = i * 2.399963f, speed = .3f + .05f * (i % 3);
        const float height = std::max(0.f, (.65f + .08f * (i % 4)) * seconds - 1.75f * seconds * seconds);
        const Vec3 p = center + (right * std::cos(a) + up * std::sin(a)) * (speed * seconds) + normal * height;
        mesh.rounded_box(p, right, normal, .018f * fade, .014f * fade, .014f * fade, .006f * fade, color);
    }
}
} // namespace nxrt::games::pkp::vr_food_mesh
