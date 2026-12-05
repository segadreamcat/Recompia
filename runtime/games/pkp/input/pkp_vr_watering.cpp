// SPDX-License-Identifier: GPL-3.0-or-later
// Either controller can direct native Water Gun, including the hand free after planting.
#include "input/pkp_vr_watering.h"
#include "core/pkp_held_item.h"
#include "core/pkp_settings.h"
#include "input/pkp_aim.h"
#include "input/pkp_play.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/input_source.h"
#include "nxrt/qpc.h"
#include "nxrt/spatial_math.h"
#include "nxrt/xr.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_hands.h"
#include "render/pkp_vr_photo.h"
#include "ui/pkp_menu.h"
namespace nxrt::games::pkp {
namespace {
struct State {
    uint64_t base = 0;
    int hand = 1;
    bool active = false, down[2] = {}, watering = false;
} g;
void game_frame(::Ctx*) {
    const auto head = xr::head_view();
    const auto player = held_item::player(g.base);
    g.active = xr::running() && head.valid && vr_camera::first_person_active() && play_follow_live() &&
               settings::get_bool(settings::Key::VrPhysicalPlanting) && guest::ok(player + layout::kSelectedMove, 1) &&
               guest::rd<uint8_t>(player + layout::kSelectedMove) == layout::kWaterGunSkill && !menu_has_selection() &&
               !vr_inventory::busy() && !vr_handset::busy() && !vr_photo::active() && !vr_avatar::body_visible() &&
               !vr_hands::tool_active(0) && !vr_hands::tool_active(1);
    const xr::HandView hands[] = {xr::hand_view(0), xr::hand_view(1)};
    bool down[2];
    for (int h = 0; h < 2; ++h) {
        down[h] = hands[h].grip.valid && hands[h].grip.reference_epoch == head.reference_epoch && hands[h].trigger > .65f;
        if (down[h] && !g.down[h])
            g.hand = h;
    }
    g.watering = g.active && down[g.hand];
    if (g.active) {
        const auto hand = hands[g.hand].aim.valid ? hands[g.hand].aim : hands[g.hand].grip;
        const auto p = spatial::vec(hand.pos), d = spatial::rotate(hand.quat, {0, 0, -1});
        const float point[] = {p.x, p.y, p.z}, end[] = {p.x + d.x, p.y + d.y, p.z + d.z};
        float eye[3], far_point[3], dir[3];
        if (hand.valid && hand.reference_epoch == head.reference_epoch && vr_camera::reference_point(point, head.reference_epoch, eye) &&
            vr_camera::reference_point(end, head.reference_epoch, far_point)) {
            for (int i = 0; i < 3; ++i)
                dir[i] = far_point[i] - eye[i];
            aim::held_ray(qpc::now_ns(), eye, dir);
            // The action-start hook snapshots the chosen hand ray; the native
            // Water Gun owns range, soil effects, stamina and repeat timing.
        } else
            g.watering = false;
    }
    for (int h = 0; h < 2; ++h)
        g.down[h] = down[h];
}
void install(const FeatureInstall& in) { g.base = in.base; }
void remove() { g = {}; }
} // namespace
void vr_watering::merge_input(uint64_t& buttons, uint64_t& capture) {
    if (!g.active || vr_hands::tool_active(0) || vr_hands::tool_active(1))
        return;
    capture |= hid::btn(hid::kBtnZR) | hid::btn(hid::kBtnZL);
    if (g.watering)
        buttons |= hid::btn(hid::kBtnZR);
}
const Feature kVrWateringFeature = {.name = "vr_watering", .install = &install, .remove = &remove, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
