// SPDX-License-Identifier: GPL-3.0-or-later
// Overhead chatter retains the native speaker projection and bubble tail.
#include "ui/pkp_vr_world_labels.h"
#include "core/pkp_settings.h"
#include "nxrt/log.h"
#include "nxrt/qpc.h"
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
void preserve(xr::SpatialScene& scene) {
    scene.preserved_count = 0;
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
        auto* r = scene.preserved[scene.preserved_count++];
        r[0] = x0;
        r[1] = y0;
        r[2] = x1 - x0;
        r[3] = y1 - y0;
    }
}
} // namespace nxrt::games::pkp::vr_world_labels
