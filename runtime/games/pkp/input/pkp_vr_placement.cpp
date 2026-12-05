// SPDX-License-Identifier: GPL-3.0-or-later
// Physical equipped-item placement drives the native target/validation/input paths.
#include "input/pkp_vr_placement.h"
#include "core/pkp_held_item.h"
#include "core/pkp_settings.h"
#include "input/pkp_aim.h"
#include "input/pkp_vr_action_context.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/input_source.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_hand_mesh.h"
#include "render/pkp_vr_hands.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_photo.h"
#include "ui/pkp_menu.h"
#include "ui/pkp_vr_widgets.h"
#include <atomic>
namespace nxrt::games::pkp {
namespace {
using namespace spatial;
struct State {
    uint64_t base = 0, until = 0, pulse = 0, cooldown = 0, contact = 0, epoch = 0;
    held_item::Stack stack;
    bool active = false, seed = false, valid = false, trigger[2] = {}, pending = false, consumed = false;
    int hand = 1;
    float roll = 0;
    Vec3 palm{}, target{}, preview{}, right{1, 0, 0}, up{0, 1, 0};
    float world[3] = {};
    std::atomic<bool> playing{false};
} g;
void frame(bool playing, double, play::GameFrame*) { g.playing = playing; }
void reset() {
    g.active = g.valid = false;
    g.until = g.contact = 0;
    for (int h = 0; h < 2; ++h)
        g.trigger[h] = xr::hand_view(h).trigger > .65f;
    // The short ray lease survives native input-lock transitions while the
    // accepted placement consumes its preview; it expires without new tracking.
}
void game_frame(::Ctx* c) {
    const auto now = qpc::now_ns();
    const auto head = xr::head_view();
    if (!xr::running() || !head.valid || !g.playing || !vr_camera::first_person_active() || menu_has_selection() || vr_inventory::busy() ||
        vr_handset::busy() || vr_photo::active() || vr_avatar::swimming()) {
        reset();
        return;
    }
    held_item::Stack stack;
    if (!held_item::selected(c, g.base, g.stack.index, stack)) {
        reset();
        g.stack = {};
        return;
    }
    const auto record = items::record(c, g.base, stack.id);
    const bool seed =
        guest::ok(record + layout::kItemUseAction, 2) && guest::rd<uint16_t>(record + layout::kItemUseAction) == layout::kPlantSeedAction;
    const auto plant = vr_action_context::button(layout::kPlantGuideText), place = vr_action_context::button(layout::kPlaceGuideText);
    const bool changed = stack.address != g.stack.address || stack.id != g.stack.id || head.reference_epoch != g.epoch;
    if (changed) {
        g.pending = g.consumed = false;
        g.contact = 0;
        g.roll = 0;
        g.epoch = head.reference_epoch;
    }
    if (!changed && stack.count < g.stack.count)
        g.consumed = true;
    g.stack = stack;
    g.seed = seed;
    if (!(seed ? settings::get_bool(settings::Key::VrPhysicalPlanting) : settings::get_bool(settings::Key::VrControllerBuilding)) ||
        (!seed && !place)) {
        reset();
        return;
    }
    const int picked = held_item::picked_hand(now);
    if (picked >= 0) {
        g.hand = picked;
        g.pending = g.consumed = false;
    }
    const auto hv = xr::hand_view(g.hand);
    if (!hv.grip.valid || hv.grip.reference_epoch != head.reference_epoch || vr_hands::tool_active(g.hand)) {
        reset();
        return;
    }
    g.active = true;
    const auto f = vr_hand_mesh::frame(hv, g.hand);
    g.palm = vr_hand_mesh::point(f, {0, .40f, .12f});
    g.right = norm(vr_hand_mesh::direction(f, {1, 0, 0}));
    g.up = norm(vr_hand_mesh::direction(f, {0, 0, 1}));
    const auto aim = hv.aim.valid && hv.aim.reference_epoch == head.reference_epoch ? hv.aim : hv.grip;
    Vec3 origin = seed ? g.palm : vec(aim.pos), direction = seed ? Vec3{0, -1, -.001f} : rotate(aim.quat, {0, 0, -1});
    const float p[] = {origin.x, origin.y, origin.z}, end[] = {origin.x + direction.x, origin.y + direction.y, origin.z + direction.z};
    float eye[3], ray_end[3], dir[3];
    if (!vr_camera::reference_point(p, head.reference_epoch, eye) || !vr_camera::reference_point(end, head.reference_epoch, ray_end)) {
        reset();
        return;
    }
    for (int i = 0; i < 3; ++i)
        dir[i] = ray_end[i] - eye[i];
    aim::held_ray(now, eye, dir);
    float target[3];
    g.valid = aim::vr_place_target(target, eye, dir);
    const bool trigger = hv.trigger > .65f;
    if (g.valid) {
        if (seed)
            target[1] -= 50.f; // soil surface below the validated open planting cell
        std::copy(target, target + 3, g.world);
        float local[3];
        g.valid = vr_camera::world_point(target, head.reference_epoch, local);
        g.target = vec(local);
        g.preview = seed ? g.palm : g.target;
    }
    const auto component = guest::deref(held_item::player(g.base) + layout::kAction);
    const bool idle = guest::ok(component + layout::kActionId, 2) && guest::rd<uint16_t>(component + layout::kActionId) == 0;
    if (seed) {
        const bool touching = g.valid && length(g.palm - g.target) < .20f;
        const bool on_soil = touching && plant && !g.pending && !g.consumed;
        if (!on_soil)
            g.contact = 0;
        else if (!g.contact)
            g.contact = now;
        if (on_soil && idle && now >= g.cooldown && now - g.contact > 300000000ull) {
            g.pulse = plant;
            g.until = now + 100000000ull;
            g.cooldown = now + 1000000000ull;
            g.pending = true;
            xr::haptic(g.hand, .18f, .035f);
            notices::post("vr-plant", "Plant requested. Select Water Gun; either controller trigger aims and waters.", 5);
        }
        // A rejected native plant may be retried only after withdrawing the hand.
        if (g.pending && !touching && now > g.cooldown && !g.consumed)
            g.pending = false;
    } else {
        const Vec3 r = rotate(aim.quat, {1, 0, 0});
        const Vec3 u = rotate(aim.quat, {0, 1, 0});
        const float roll = std::atan2(r.y, u.y);
        if (changed)
            g.roll = roll;
        const auto first_rotate = vr_action_context::button(layout::kRotateGuideText);
        const auto rotate_button = first_rotate ? first_rotate : vr_action_context::button(layout::kRotateAlternateGuideText);
        if (g.valid && rotate_button && std::fabs(roll - g.roll) > .85f && now >= g.cooldown) {
            g.roll = roll;
            g.pulse = rotate_button;
            g.until = now + 90000000ull;
            g.cooldown = now + 250000000ull;
            xr::haptic(g.hand, .08f, .02f);
        } else if (g.valid && place && trigger && !g.trigger[g.hand] && idle && now >= g.cooldown) {
            g.pulse = place;
            g.until = now + 100000000ull;
            g.cooldown = now + 300000000ull;
            xr::haptic(g.hand, .18f, .03f);
        }
    }
    g.trigger[g.hand] = trigger;
}
void install(const FeatureInstall& in) { g.base = in.base; }
void remove() {
    reset();
    g.playing = false;
    g.base = 0;
    g.stack = {};
    g.hand = 1;
    g.pending = g.consumed = false;
    g.cooldown = 0;
}
void line(xr::SpatialScene& scene, Vec3 a, Vec3 b, Vec3 color) {
    const auto across = norm(cross(b - a, vec(xr::head_view().center) - (a + b) * .5f)) * .002f;
    MeshWriter w(scene);
    w.triangle(a - across, b - across, b + across, color);
    w.triangle(a - across, b + across, a + across, color);
}
} // namespace
bool vr_placement::captured(int hand) { return g.active && g.hand == hand; }
void vr_placement::merge_input(uint64_t& buttons, uint64_t& capture) {
    if (g.active)
        capture |= hid::btn(g.hand ? hid::kBtnR : hid::kBtnL) | hid::btn(g.hand ? hid::kBtnZR : hid::kBtnZL);
    if (g.active && qpc::now_ns() < g.until)
        buttons |= g.pulse;
}
void vr_placement::draw(xr::SpatialScene& scene) {
    if (!g.active)
        return;
    const auto color = g.valid ? Vec3{.15f, 1, .65f} : Vec3{1, .25f, .15f};
    if (g.seed) {
        if (!g.pending && !g.consumed)
            MeshWriter(scene).rounded_box(g.palm, g.right, g.up, .032f, .046f, .025f, .012f, {.42f, .2f, .055f});
        if (g.valid) {
            line(scene, g.target + Vec3{-.12f, 0, 0}, g.target + Vec3{.12f, 0, 0}, color);
            line(scene, g.target + Vec3{0, 0, -.12f}, g.target + Vec3{0, 0, .12f}, color);
        }
    } else if (g.valid) {
        const float half = 49.f / xr::world_scale();
        Vec3 corners[8];
        for (int i = 0; i < 8; ++i)
            corners[i] = g.preview + Vec3{(i & 1) ? half : -half, (i & 2) ? half : -half, (i & 4) ? half : -half};
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 3; ++j)
                if (!(i & (1 << j)))
                    line(scene, corners[i], corners[i | (1 << j)], color);
        line(scene, g.palm, g.preview, color);
    }
}
const Feature kVrPlacementFeature = {
    .name = "vr_placement", .install = &install, .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
