// SPDX-License-Identifier: GPL-3.0-or-later
// A marker for the same native solid-cell query used by physical move targeting.
#include "render/pkp_vr_feedback.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "core/pkp_settings.h"
#include "input/pkp_aim.h"
#include "input/pkp_play.h"
#include "input/pkp_vr_inventory.h"
#include "input/pkp_vr_placement.h"
#include "input/pkp_vr_target_latch.h"
#include "nxrt/qpc.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_hands.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_photo.h"
#include "ui/pkp_menu.h"
#include <atomic>
#include <cmath>
namespace nxrt::games::pkp {
namespace {
using namespace spatial;
struct State {
    uint64_t base = 0, sampled = 0, impact = 0;
    float target[3] = {}, hit[3] = {};
    uint16_t action = 0;
    vr_feedback::TargetLatch latch[2];
    bool valid = false;
    std::atomic<bool> playing{false};
} g;
void frame(bool playing, double, play::GameFrame*) { g.playing = playing; }
void install(const FeatureInstall& in) { g.base = in.base; }
void game_frame(::Ctx*) {
    const uint64_t player = guest::deref(guest::deref(g.base + layout::kPlayerManager) + layout::kManagerPlayer);
    const uint64_t component = guest::deref(player + layout::kAction);
    const auto action = guest::ok(component, layout::kActionId + 2) ? guest::rd<uint16_t>(component + layout::kActionId) : 0;
    const bool ability=action>=layout::kFirstMoveAction&&action<=layout::kLastMoveAction;
    const bool active = vr_camera::first_person_active() && (g.playing || (ability && play_follow_live())) && !menu_has_selection() &&
                        !vr_avatar::body_visible() && !vr_inventory::busy() && !vr_handset::busy() && !vr_photo::active() &&
                        (settings::get_bool(settings::Key::VrTargetMarker) || settings::get_bool(settings::Key::VrTargetHaptics));
    if (!active) {
        g.latch[0] = g.latch[1] = {};
        g.valid = false;
        g.impact = 0;
        return;
    }
    const auto now = qpc::now_ns();
    if ((g.playing || !g.valid) && now - g.sampled > 50000000ull) {
        g.sampled = now;
        g.valid = aim::vr_target(g.target);
    }
    if (action != g.action && ability && g.valid)
        vr_feedback::strike(g.target);
    g.action = action;
    for (int hand = 0; hand < 2; ++hand) {
        const auto hv = xr::hand_view(hand);
        const bool ready = settings::get_bool(settings::Key::VrTargetHaptics) && g.valid && hv.grip.valid && vr_hands::tool_active(hand);
        if (g.latch[hand].update(ready, g.target, now))
            xr::haptic(hand, .10f * static_cast<float>(settings::get_double(settings::Key::VrHapticStrength)), .022f);
    }
}
void remove() {
    g.valid = false;
    g.impact = 0;
    g.playing = false;
}
void line(xr::SpatialScene& scene, Vec3 a, Vec3 b, Vec3 color, float width) {
    const auto head = xr::head_view();
    const Vec3 d = b - a;
    const Vec3 across = norm(cross(d, vec(head.center) - (a + b) * .5f)) * width;
    MeshWriter w(scene);
    w.triangle(a - across, b - across, b + across, color);
    w.triangle(a - across, b + across, a + across, color);
}
} // namespace
void vr_feedback::strike(const float world[3]) {
    std::copy(world, world + 3, g.hit);
    g.impact = qpc::now_ns();
}
void vr_feedback::draw(xr::SpatialScene& scene) {
    if (!g.valid || vr_placement::captured(0) || vr_placement::captured(1) || !settings::get_bool(settings::Key::VrTargetMarker))
        return;
    Vec3 p[8];
    for (int i = 0; i < 8; ++i) {
        float w[3] = {g.target[0] + ((i & 1) ? 50.5f : -50.5f), g.target[1] + ((i & 2) ? 50.5f : -50.5f),
                      g.target[2] + ((i & 4) ? 50.5f : -50.5f)},
              v[3];
        if (!vr_camera::world_point(w, xr::head_view().reference_epoch, v))
            return;
        p[i] = vec(v);
    }
    const auto now = qpc::now_ns();
    const bool pulse = g.impact && now - g.impact < 280000000ull &&
                       std::fabs(g.target[0] - g.hit[0]) + std::fabs(g.target[1] - g.hit[1]) + std::fabs(g.target[2] - g.hit[2]) < 1.f;
    const Vec3 color = pulse ? Vec3{1, .65f, .12f} : Vec3{.1f, .8f, .85f};
    for (int i = 0; i < 8; ++i)
        for (int axis = 0; axis < 3; ++axis)
            if (!(i & (1 << axis))) {
                Vec3 a = p[i], b = p[i | (1 << axis)];
                line(scene, a, a + (b - a) * .17f, color, .0025f);
                line(scene, b, b + (a - b) * .17f, color, .0025f);
            }
}
const Feature kVrFeedbackFeature = {
    .name = "vr_feedback", .install = &install, .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
