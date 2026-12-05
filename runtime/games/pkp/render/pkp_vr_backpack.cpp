// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/pkp_vr_backpack.h"
#include "render/pkp_vr_camera_model.h"
#include "core/pkp_settings.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_tool_mesh.h"
#include <algorithm>
#include <array>
#include <cmath>
namespace nxrt::games::pkp::vr_backpack {
void draw(xr::SpatialScene& scene, const vr_inventory::Panel& panel) {
    using namespace spatial;
    MeshWriter mesh(scene);
    const Vec3 center = vec(panel.center), right = vec(panel.right), up = vec(panel.up), normal = cross(right, up),
               body = vec(panel.bag_center);
    const float angle = panel.open * 2.65f, c = std::cos(angle), s = std::sin(angle);
    auto point = [&](const float* p, bool flap) {
        Vec3 v{p[0] * .832f, p[1] * .78f, p[2] * .27f};
        const float cushion = std::max(0.f, 1 - 4 * p[0] * p[0]) * std::max(0.f, 1 - 4 * p[1] * p[1]);
        v.z += (p[2] >= 0 ? 1.f : -1.f) * .008f * cushion;
        if (flap) {
            const float y = v.y - .0182f, z = v.z - .11f;
            v.y = .0182f + y * c - z * s;
            v.z = .11f + y * s + z * c;
        }
        return body + right * v.x + up * v.y + normal * v.z;
    };
    for (int part = 0; part < 2; ++part) {
        const auto vertices = part ? vr_tool_mesh::backpack_flap() : vr_tool_mesh::backpack();
        for (size_t i = 0; i + 2 < vertices.size(); i += 3) {
            const Vec3 triangle[] = {vec(vertices[i].point), vec(vertices[i + 1].point), vec(vertices[i + 2].point)};
            const float tone = vertices[i].color[0];
            const float light = std::clamp(tone / .31352f, .60f, 1.f);
            auto emit = [&](const Vec3* polygon, int count, Vec3 color) {
                auto at = [&](Vec3 v) {
                    const float p[] = {v.x, v.y, v.z};
                    return point(p, part != 0);
                };
                for (int j = 1; j + 1 < count; ++j)
                    mesh.triangle(at(polygon[0]), at(polygon[j]), at(polygon[j + 1]), color, -1,
                                  {polygon[0].x * .832f + polygon[0].z * .27f, polygon[0].y * .78f, 0},
                                  {polygon[j].x * .832f + polygon[j].z * .27f, polygon[j].y * .78f, 0},
                                  {polygon[j + 1].x * .832f + polygon[j + 1].z * .27f, polygon[j + 1].y * .78f, 0});
            };
            if (tone < .03f) {
                emit(triangle, 3, {.024f, .03f, .04f});
                continue;
            }
            for (int half = 0; half < 2; ++half) {
                std::array<Vec3, 4> polygon;
                int count = 0;
                for (int j = 0; j < 3; ++j) {
                    const Vec3 a = triangle[j], b = triangle[(j + 1) % 3];
                    const bool inside_a = half ? a.y >= 0 : a.y < 0, inside_b = half ? b.y >= 0 : b.y < 0;
                    if (inside_a)
                        polygon[count++] = a;
                    if (inside_a != inside_b)
                        polygon[count++] = a + (b - a) * (-a.y / (b.y - a.y));
                }
                emit(polygon.data(), count, (half ? Vec3{.61f, .035f, .05f} : Vec3{.83f, .85f, .79f}) * light);
            }
        }
    }
    mesh.rounded_box(body + normal * .14f, right, up, .754f, .014f, 0, .007f, {.025f, .03f, .04f});
    // Small sewn stitches along the red/white panel seam.
    for (int i = 0; i < 34; ++i) {
        const float x = -.35f + i * .021f;
        mesh.quad(body + right * x + normal * .150f + up * .010f, right, up, .010f, .0018f, {.78f, .69f, .54f});
        mesh.quad(body + right * x + normal * .150f - up * .010f, right, up, .010f, .0018f, {.78f, .69f, .54f});
    }
    // The native item slots sit inside the opening, with the front flap folded below them.
    if (panel.open > .85f)
        mesh.quad(center, right, up, panel.width, panel.height, {1, 1, 1}, 2);
    float* r = scene.picture_rect + 4;
    const float scale = static_cast<float>(settings::get_double(settings::Key::VrHudScale));
    r[0] = .5f - .5f * scale;
    r[1] = .5f - .28125f * scale;
    r[2] = scale;
    r[3] = .5625f * scale;
    // A round clasp rides the flap rather than floating above the item display.
    const float clasp_point[] = {0, .10f, .40f};
    const Vec3 flap_up = up * c + normal * s, flap_normal = cross(right, flap_up);
    const Vec3 clasp = point(clasp_point, true) + flap_normal * .006f;
    mesh.rounded_box(clasp, right, flap_up, .074f, .074f, .008f, .037f, {.025f, .03f, .04f});
    mesh.rounded_box(clasp + flap_normal * .006f, right, flap_up, .048f, .048f, .004f, .024f, {.9f, .92f, .88f});
    mesh.rounded_box(clasp + flap_normal * .009f, right, flap_up, .023f, .023f, 0, .0115f, {.6f, .67f, .7f});
    if (panel.open <= .85f) return;
    const Vec3 camera = center + right * (panel.width * .5f + .09f);
    const RigidPose camera_pose{camera-normal*.015f,right*(-1),up,normal*(-1)};
    vr_camera_model::draw(scene,camera_pose,1,.30f,true);
    const Vec3 highlight{.15f, .95f, .65f};
    if (panel.hovered) {
        const auto* r = panel.hover;
        const auto at = center + right * ((r[0] + r[2] * .5f - .5f) * panel.width) +
                        up * ((.5f - r[1] - r[3] * .5f) * panel.height) + normal * .005f;
        const float w = r[2] * panel.width, h = r[3] * panel.height;
        mesh.quad(at + up * (h * .5f), right, up, w, .003f, highlight);
        mesh.quad(at - up * (h * .5f), right, up, w, .003f, highlight);
        mesh.quad(at + right * (w * .5f), right, up, .003f, h, highlight);
        mesh.quad(at - right * (w * .5f), right, up, .003f, h, highlight);
    }
    if (panel.pointing) {
        const auto from = vec(panel.pointer_from), to = vec(panel.pointer_to) + normal * .006f;
        const auto across = norm(cross(to - from, normal)) * .0015f;
        mesh.triangle(from - across, to - across, to + across, highlight);
        mesh.triangle(from - across, to + across, from + across, highlight);
        mesh.rounded_box(to, right, up, .009f, .009f, .002f, .0045f, highlight);
    }
}
} // namespace nxrt::games::pkp::vr_backpack
