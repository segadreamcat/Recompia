// SPDX-License-Identifier: GPL-3.0-or-later
// Readable pinned native conversations and enlarged, touchable native responses.
#include "ui/pkp_vr_dialogue.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/input_source.h"
#include "nxrt/qpc.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_crafting.h"
#include "render/pkp_vr_hand_mesh.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_photo.h"
#include "ui/pkp_menu.h"
#include "ui/pkp_menu_touch.h"
#include "ui/pkp_vr_widgets.h"
#include <atomic>
namespace nxrt::games::pkp {
namespace {
using namespace spatial;
struct State {
    std::atomic<bool> playing{false};
    bool active = false, placed = false, armed[2] = {true, true};
    uint64_t epoch = 0, touched = 0, pulse_until = 0;
    Vec3 center{}, right{}, up{0, 1, 0}, normal{}, buttons{};
} g;
void frame(bool playing, double, play::GameFrame*) { g.playing = playing; }
void game_frame(::Ctx*) {
    const auto head = xr::head_view();
    const bool active = xr::running() && head.valid && !g.playing && settings::get_bool(settings::Key::VrTouchDialogue) &&
                        settings::get_bool(settings::Key::VrFirstPerson) && !vr_inventory::busy() && !vr_handset::busy() &&
                        !vr_photo::active() && !vr_crafting::active() && !vr_avatar::riding();
    if (!active || head.reference_epoch != g.epoch) {
        g.placed = false;
        g.armed[0] = g.armed[1] = true;
        g.pulse_until = 0;
    }
    g.active = active;
    g.epoch = head.reference_epoch;
    menu_touch::set_dialogue_active(active);
}
void remove() {
    menu_touch::set_dialogue_active(false);
    g.playing = false;
    g.active = g.placed = false;
    g.pulse_until = 0;
}
void image(xr::SpatialScene& scene, Vec3 center, Vec3 right, Vec3 up, float width, float height, float u0, float v0, float u1, float v1) {
    MeshWriter w(scene);
    const Vec3 a = center - right * (width * .5f) + up * (height * .5f), b = a - up * height, d = a + right * width, c = b + right * width;
    w.triangle(a, b, c, {1, 1, 1}, 2, {u0, v0, 0}, {u0, v1, 0}, {u1, v1, 0});
    w.triangle(a, c, d, {1, 1, 1}, 2, {u0, v0, 0}, {u1, v1, 0}, {u1, v0, 0});
}
} // namespace
bool vr_dialogue::active() { return g.active; }
bool vr_dialogue::draw(xr::SpatialScene& scene, const float*) {
    if (!g.active)
        return false;
    const auto head = xr::head_view();
    const auto now = qpc::now_ns();
    if (!g.placed) {
        Vec3 forward = rotate(head.quat, {0, 0, -1});
        forward.y = 0;
        if (length(forward) < .2f)
            forward = {0, 0, -1};
        forward = norm(forward);
        g.right = norm(cross(forward, {0, 1, 0}));
        g.normal = forward * (-1.f);
        g.center = vec(head.center) + forward * 1.25f + Vec3{0, .22f, 0};
        // Touch buttons sit low at chest height, out of the way of the conversation text above them.
        g.buttons = vec(head.center) + forward * .50f + Vec3{0, -.34f, 0};
        g.placed = true;
    }
    // Keep the original native conversation visible at a fixed, readable distance.
    image(scene, g.center, g.right, g.up, 1.8f, 1.8f, 0, 0, 1, 1);
    menu_touch::Target targets[6];
    const size_t n = menu_touch::targets(targets, 6);
    // A plain conversation gets one small "next" button. Menus with their own cursor (the bag, shops) get none:
    // A there is not "continue", and the old full-width label floated over them.
    const bool next = !n && !menu_has_selection();
    for (size_t i = 0; i < (n ? n : next ? 1 : 0); ++i) {
        const Vec3 center = g.buttons + g.up * (n ? .12f - static_cast<float>(i) * .105f : 0.f);
        const float bw = n ? .48f : .17f, bh = n ? .09f : .055f;
        MeshWriter w(scene);
        w.rounded_box(center - g.normal * .003f, g.right, g.up, bw, bh, .005f, .012f, {.025f, .065f, .09f});
        if (n) {
            const auto& t = targets[i];
            image(scene, center + g.normal * .001f, g.right, g.up, .46f, .075f, t.x0 / 1920.f, .5f + (t.y0 / 1080.f - .5f) * .5625f,
                  t.x1 / 1920.f, .5f + (t.y1 / 1080.f - .5f) * .5625f);
        } else
            vr_widgets::text(scene, center - g.right * .033f + g.up * .008f + g.normal * .004f, g.right, g.up, .0022f, "NEXT",
                             {.85f, .9f, .95f});
        for (int h = 0; h < 2; ++h) {
            const auto hand = xr::hand_view(h);
            const auto f = vr_hand_mesh::frame(hand, h);
            if (!f.valid || hand.grip.reference_epoch != head.reference_epoch)
                continue;
            const auto tip = vr_hand_mesh::index_tip(f, hand.trigger), d = tip - center;
            const float x = dot(d, g.right), y = dot(d, g.up), depth = dot(d, g.normal);
            const bool over = std::fabs(x) < bw * .5f && std::fabs(y) < bh * .5f;
            if (depth > .045f)
                g.armed[h] = true;
            if (!over || depth < -.025f || depth > .014f || !g.armed[h] || now - g.touched < 300000000ull)
                continue;
            bool sent = false;
            if (n)
                sent =
                    menu_touch::request((targets[i].x0 + targets[i].x1) * .5f, (targets[i].y0 + targets[i].y1) * .5f, targets[i].identity);
            else if (!menu_has_selection()) {
                g.pulse_until = now + 90000000ull;
                sent = true;
            }
            if (sent) {
                g.armed[h] = false;
                g.touched = now;
                xr::haptic(h, .12f, .025f);
            }
        }
    }
    return true;
}
void vr_dialogue::merge_input(uint64_t& buttons, uint64_t& capture) {
    if (!g.active)
        return;
    capture |= hid::btn(hid::kBtnL) | hid::btn(hid::kBtnR) | hid::btn(hid::kBtnZL) | hid::btn(hid::kBtnZR);
    buttons |= menu_touch::buttons();
    if (qpc::now_ns() < g.pulse_until)
        buttons |= hid::btn(hid::kBtnA);
}
const Feature kVrDialogueFeature = {.name = "vr_dialogue", .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
