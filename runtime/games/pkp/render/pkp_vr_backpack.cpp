// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/pkp_vr_backpack.h"
#include "core/pkp_settings.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_tool_mesh.h"
#include <cmath>
namespace nxrt::games::pkp::vr_backpack {
void draw(xr::SpatialScene& scene, const vr_inventory::Panel& panel) {
    using namespace spatial;
    MeshWriter mesh(scene);
    const Vec3 center = vec(panel.center), right = vec(panel.right), up = vec(panel.up), normal = cross(right, up),
               body = vec(panel.bag_center);
    const float angle = panel.open * 2.05f, c = std::cos(angle), s = std::sin(angle);
    auto point = [&](const float* p, bool flap) {
        Vec3 v{p[0] * .64f, p[1] * .60f, p[2] * .27f};
        if (flap) {
            const float y = v.y - .014f, z = v.z - .11f;
            v.y = .014f + y * c - z * s;
            v.z = .11f + y * s + z * c;
        }
        return body + right * v.x + up * v.y + normal * v.z;
    };
    for (int part = 0; part < 2; ++part) {
        const auto vertices = part ? vr_tool_mesh::backpack_flap() : vr_tool_mesh::backpack();
        for (size_t i = 0; i + 2 < vertices.size(); i += 3)
            mesh.triangle(point(vertices[i].point, part != 0), point(vertices[i + 1].point, part != 0),
                          point(vertices[i + 2].point, part != 0), vec(vertices[i].color));
    }
    // The native item slots sit inside the opening, with the front flap folded below them.
    if (panel.open > .65f)
        mesh.quad(center, right, up, panel.width, panel.height, {1, 1, 1}, 2);
    float* r = scene.picture_rect + 4;
    const float scale = static_cast<float>(settings::get_double(settings::Key::VrHudScale));
    r[0] = .5f - .5f * scale;
    r[1] = .5f - .28125f * scale;
    r[2] = scale;
    r[3] = .5625f * scale;
    const Vec3 camera = center + right * (panel.width * .5f + .09f);
    mesh.quad(camera, right, up, .12f, .09f, panel.camera_hover ? Vec3{.12f, .4f, .22f} : Vec3{.06f, .07f, .09f});
    for (int i = 0; i < 16; ++i) {
        const float a = i * 6.2831853f / 16, b = (i + 1) * 6.2831853f / 16;
        const Vec3 at = camera + normal * .002f;
        mesh.triangle(at, at + (right * std::cos(a) + up * std::sin(a)) * .025f, at + (right * std::cos(b) + up * std::sin(b)) * .025f,
                      {.1f, .5f, .65f});
    }
    if (panel.item_hover)
        mesh.quad(center - up * (panel.height * .5f + .012f) + normal * .003f, right, up, .12f, .004f, {.2f, .85f, .5f});
}
} // namespace nxrt::games::pkp::vr_backpack
