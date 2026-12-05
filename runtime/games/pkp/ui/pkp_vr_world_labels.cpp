// SPDX-License-Identifier: GPL-3.0-or-later
// Native overhead chatter is sampled separately from the HUD at a bounded reading size.
#include "ui/pkp_vr_world_labels.h"
#include "core/pkp_settings.h"
#include "nxrt/log.h"
#include "nxrt/qpc.h"
#include "nxrt/spatial_mesh.h"
#include "ui/pkp_menu_draw.h"
#include "ui/pkp_menu_internal.h"
#include <algorithm>
#include <array>
#include <mutex>
namespace nxrt::games::pkp::vr_world_labels {
namespace {
struct Label {
    uint64_t pane = 0, time = 0;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
std::array<Label, xr::SpatialScene::kMaxPreservedRegions> labels{};
std::mutex mutex;
void drawn(uint64_t pane, const float* m, uint32_t size, uint8_t anchor) {
    menu_detail::Pane p;
    for (int i = 0; i < 16; ++i)
        if (!std::isfinite(m[i]))
            return;
    if (!menu_detail::rect_from(m, m[14], size, anchor, &p) || p.area() < 16 || p.area() > 1920.f * 1080 * .25f)
        return;
    static bool logged = false;
    if (!logged) {
        logged = true;
        NXLOG_I("vr", "native overhead chatter retained at speaker: rect %.0f,%.0f..%.0f,%.0f", p.x0, p.y0, p.x1, p.y1);
    }
    std::lock_guard lock(mutex);
    auto* slot = &labels[0];
    for (auto& l : labels) {
        if (l.pane == pane) {
            slot = &l;
            break;
        }
        if (l.time < slot->time)
            slot = &l;
    }
    *slot = {pane, qpc::now_ns(), p.x0 - 32, p.y0 - 20, p.x1 + 32, p.y1 + 48};
}
} // namespace
void install() { menu_draw::observe("Window_0200_win_balloon_overhead", drawn); }
Regions snapshot() {
    Regions regions;
    const auto now = qpc::now_ns();
    const float scale = static_cast<float>(settings::get_double(settings::Key::VrHudScale));
    std::lock_guard lock(mutex);
    for (const auto& l : labels) {
        if (!l.time || now < l.time || now - l.time > 100000000ull)
            continue;
        const float x0 = std::clamp(.5f + (l.x0 / 1920.f - .5f) * scale, 0.f, 1.f),
                    x1 = std::clamp(.5f + (l.x1 / 1920.f - .5f) * scale, 0.f, 1.f);
        const float y0 = std::clamp(.5f + (l.y0 / 1080.f - .5f) * .5625f * scale, 0.f, 1.f),
                    y1 = std::clamp(.5f + (l.y1 / 1080.f - .5f) * .5625f * scale, 0.f, 1.f);
        if (x1 <= x0 || y1 <= y0)
            continue;
        auto& anchor = regions.anchors[regions.count];
        anchor[0] = (l.x0 + l.x1) * .5f / 1920.f;
        anchor[1] = .5f + (l.y1 / 1080.f - .5f) * .5625f;
        auto* r = regions.rects[regions.count++].data();
        r[0] = x0;
        r[1] = y0;
        r[2] = x1 - x0;
        r[3] = y1 - y0;
    }
    return regions;
}
void draw(xr::SpatialScene& scene, const xr::EyeView& head, const Regions& regions) {
    using namespace spatial;
    if (!head.valid)
        return;
    MeshWriter mesh(scene);
    const float* source = scene.picture_rect + 4;
    if (source[2] <= 0 || source[3] <= 0)
        return;
    const auto source_view = xr::game_present();
    if (!source_view.world || !source_view.fov_ok || !source_view.view.valid ||
        source_view.view.reference_epoch != head.reference_epoch)
        return;
    const auto& view = source_view.view;
    const auto right = rotate(view.quat, {1, 0, 0}), up = rotate(view.quat, {0, 1, 0});
    constexpr float distance = 3.f, reduction = .5f;
    const float horizontal = source_view.fov[1] - source_view.fov[0], vertical = source_view.fov[2] - source_view.fov[3];
    if (!std::isfinite(horizontal) || !std::isfinite(vertical) || horizontal <= 0 || vertical <= 0)
        return;
    for (uint32_t i = 0; i < regions.count; ++i) {
        const auto& r = regions.rects[i];
        const float width = distance * horizontal * r[2] * reduction, height = distance * vertical * r[3] * reduction;
        // HUD insetting changes where the pixels are sampled, not the speaker's
        // projected position. Match the source camera's lens and pose as well.
        const float u = regions.anchors[i][0], v = regions.anchors[i][1];
        if (u < 0 || u > 1 || v < 0 || v > 1) continue;
        const Vec3 local{distance * (source_view.fov[0] + horizontal * u),
                         distance * (source_view.fov[2] - vertical * v) + height * .5f, -distance};
        const auto center = vec(view.pos) + rotate(view.quat, local);
        const auto a = center - right * (width * .5f) + up * (height * .5f), b = a - up * height, c = b + right * width,
                   d = a + right * width;
        const float u0 = (r[0] - source[0]) / source[2], v0 = (r[1] - source[1]) / source[3], u1 = u0 + r[2] / source[2],
                    v1 = v0 + r[3] / source[3];
        mesh.triangle(a, b, c, {1, 1, 1}, 2, {u0, v0, 0}, {u0, v1, 0}, {u1, v1, 0});
        mesh.triangle(a, c, d, {1, 1, 1}, 2, {u0, v0, 0}, {u1, v1, 0}, {u1, v0, 0});
    }
}
} // namespace nxrt::games::pkp::vr_world_labels
