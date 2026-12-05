// SPDX-License-Identifier: GPL-3.0-or-later
// Pocket-drawn native menu display. Menu data and selection remain owned by the
// game.
#include "render/pkp_vr_handset.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_device_pose.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/input_source.h"
#include "nxrt/key_state.h"
#include "nxrt/log.h"
#include "nxrt/qpc.h"
#include "nxrt/spatial_grab.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_hands.h"
#include "render/pkp_vr_photo.h"
#include "render/pkp_vr_tool_mesh.h"
#include "ui/pkp_menu.h"
#include "ui/pkp_menu_touch.h"
#include "ui/pkp_vr_menu.h"
#include "ui/pkp_vr_widgets.h"
#include <algorithm>
#include <atomic>
#include <cmath>
namespace nxrt::games::pkp {
namespace {
using namespace nxrt::spatial;
using V = Vec3;
enum class Mode { Closed, Drawing, Opening, Open, Closing };
struct State {
    Mode mode = Mode::Closed;
    bool grip[2] = {}, owned[2] = {}, tip_valid[2] = {}, armed = true, home = true;
    V tip[2], center, right, up, normal, screen;
    Grabbable object;
    bool align_draw = false, layout_candidate = true, local_menu = false, menu_key = false, opened_pause = false;
    uint64_t layout_since = 0;
    V stow_front, forward{0, 0, -1};
    int hand = 0;
    float width = .30f, height = .42f, screen_width = .24f, screen_height = .28f;
    float shell = 0, hover_x = 0, hover_y = 0;
    bool hover = false;
    uint64_t shell_since = 0, epoch = 0, since = 0, until = 0, pulse = 0, next = 0, touched = 0, free_since = 0;
} g;
std::atomic<bool> g_playing{false};
void press(hid::NpadButtonBit bit, uint64_t now) {
    g.pulse = hid::btn(bit);
    g.until = now + 100000000ull;
}
void close() {
    vr_menu::set_active(false);
    g.local_menu = g.opened_pause = false;
    g.free_since = 0;
    g.mode = Mode::Closed;
    g.object.clear();
    g.align_draw = false;
    g.home = g.layout_candidate = true;
    g.layout_since = 0;
    g.hover = false;
    g.shell = 0;
    g.shell_since = 0;
    g.armed = true;
    menu_touch::cancel();
    menu_touch::set_active(false);
}
void finish_local_menu() {
    if (g.local_menu && g.opened_pause && menu_has_selection())
        press(hid::kBtnB, qpc::now_ns());
    close();
}
void frame(bool playing, double, play::GameFrame*) { g_playing = playing; }
void game_frame(::Ctx*) {
    const uint64_t now = qpc::now_ns();
    const auto head = xr::head_view();
    if (!xr::running() || !head.valid) {
        close();
        g.owned[0] = g.owned[1] = false;
        return;
    }
    if (g.epoch != head.reference_epoch) {
        close();
        g.epoch = head.reference_epoch;
    }
    const bool menu_key = key_state::down_by_name("F10");
    if (menu_key && !g.menu_key && !vr_inventory::busy() && !vr_photo::active()) {
        if (vr_menu::active()) {
            if (g.local_menu)
                finish_local_menu();
            else
                vr_menu::set_active(false);
        } else {
            if (g.mode == Mode::Closed) {
                V normal = norm(rotate(head.quat, {0, 0, 1}));
                V right = norm(cross({0, 1, 0}, normal)), up = cross(normal, right);
                g.object.hold(1, vec(head.center), head.quat, {vec(head.center) - normal * .6f - up * .12f, right, up, normal});
                g.object.release();
                g.mode = Mode::Open;
                g.hand = 1;
                g.since = now;
                g.shell_since = now - 400000000ull;
                g.local_menu = true;
                g.armed = false;
                if (g_playing && !menu_has_selection()) {
                    press(hid::kBtnPlus, now);
                    g.opened_pause = true;
                }
            }
            vr_menu::set_active(true);
            menu_touch::cancel();
        }
    }
    g.menu_key = menu_key;
    if ((!settings::get_bool(settings::Key::VrPocketDex) || !settings::get_bool(settings::Key::VrFirstPerson)) && !vr_menu::active()) {
        close();
        return;
    }
    if (g.local_menu && !vr_menu::active()) {
        finish_local_menu();
        return;
    }
    menu_touch::set_active(vr_handset::active() && !vr_menu::active());
    V forward = rotate(head.quat, {0, 0, -1});
    forward.y = 0;
    const float length = std::sqrt(dot(forward, forward));
    if (length >= .15f)
        g.forward = forward * (1 / length);
    forward = g.forward;
    const V side{-forward.z, 0, forward.x};
    bool pocket[2] = {}, fresh[2] = {};
    for (int h = 0; h < 2; ++h) {
        const auto hand = xr::hand_view(h);
        if (!hand.grip.valid) {
            g.grip[h] = g.owned[h] = false;
            continue;
        }
        const V d = vec(hand.grip.pos) - vec(head.center);
        const float lateral = std::fabs(dot(d, side)), front = dot(d, forward);
        pocket[h] = !vr_hands::tool_active(h) && d.y > -1.15f && d.y < -.42f && lateral > .18f && lateral < .7f && front > -.2f && front < .28f;
        const bool held = hand.squeeze > .5f;
        fresh[h] = held && !g.grip[h];
        if (pocket[h])
            g.owned[h] = true;
        else if (!held)
            g.owned[h] = false;
        if (held && !g.grip[h] && pocket[h]) {
            if (g.mode == Mode::Closed && g_playing && !menu_has_selection() && !vr_inventory::panel().active &&
                !vr_photo::active()) {
                g.mode = Mode::Drawing;
                g.hand = h;
                g.since = now;
                xr::haptic(h, .16f, .03f);
                NXLOG_I("vr", "pocket phone: drawing from hand %d", h);
            }
        }
        g.grip[h] = held;
    }
    const auto holding = xr::hand_view(g.hand);
    if (g.mode == Mode::Drawing) {
        if (!holding.grip.valid || now - g.since > 3000000000ull) {
            close();
            return;
        }
        const V d = vec(holding.grip.pos) - vec(head.center);
        if (d.y > -.35f || dot(d, forward) > .3f) {
            press(hid::kBtnPlus, now);
            g.mode = Mode::Opening;
            g.align_draw = true;
            const V approximate = vec(holding.grip.pos) + V{0, .12f, 0};
            const V normal = norm(vec(head.center) - approximate);
            V right = cross({0, 1, 0}, normal);
            right = spatial::length(right) > .1f ? norm(right) : norm(cross(forward, normal));
            const V up = cross(normal, right);
            const RigidPose pose{vec(holding.grip.pos) + up * .13f - normal * .02f, right, up, normal};
            g.object.hold(g.hand, vec(holding.grip.pos), holding.grip.quat,
                          vr_device_pose::initial(vr_device_pose::Device::Pokedex, g.hand, vec(holding.grip.pos), holding.grip.quat, pose));
            g.align_draw = !vr_device_pose::available(vr_device_pose::Device::Pokedex, g.hand);
            g.stow_front = d;
            g.shell = 0;
            g.shell_since = 0;
            menu_touch::set_active(true);
            g.since = now;
            g.armed = true;
            NXLOG_I("vr", "pocket phone: opening native menu");
        } else if (!g.grip[g.hand])
            close();
    }
    if (g.mode == Mode::Opening) {
        if (menu_has_selection()) {
            g.mode = Mode::Open;
            g.since = now;
            g.shell_since = now;
            NXLOG_I("vr", "pocket phone: native menu ready");
        } else if (now - g.since > 2500000000ull)
            close();
    }
    // App transitions briefly resume the follow-camera input before the next screen opens.
    // Require sustained free play before dropping the held device, rather than treating that transition as a close.
    if (g_playing && !menu_has_selection()) {
        if (!g.free_since)
            g.free_since = now;
    } else
        g.free_since = 0;
    if (g.mode == Mode::Closing) {
        if (g.free_since && now - g.free_since > 650000000ull) {
            close();
            NXLOG_I("vr", "pocket phone: stowed");
        } else if (now - g.since > 5000000000ull)
            close();
        else if (!g.free_since && now >= g.next) {
            press(hid::kBtnB, now);
            g.next = now + 350000000ull;
        }
    }
    if (g.mode == Mode::Open && !vr_menu::active() && g.free_since && now - g.free_since > 1500000000ull) {
        NXLOG_I("vr", "pocket phone: native menu closed");
        close();
        return;
    }
    if (!vr_handset::active() || !g.object.valid())
        return;
    vr_device_pose::prepare(vr_device_pose::Device::Pokedex, g.object);
    const int owner = g.object.hand();
    if (owner >= 0) {
        const auto hv = xr::hand_view(owner);
        if (!hv.grip.valid || hv.squeeze < .35f) {
            g.object.release();
            g.align_draw = false;
            NXLOG_I("vr", "pocket phone: released in place");
        } else {
            if (g.align_draw) {
                const V normal = norm(vec(head.center) - (vec(hv.grip.pos) + V{0, .12f, 0}));
                V right = cross({0, 1, 0}, normal);
                right = spatial::length(right) > .1f ? norm(right) : norm(cross(forward, normal));
                const V up = cross(normal, right);
                g.object.hold(owner, vec(hv.grip.pos), hv.grip.quat, {vec(hv.grip.pos) + up * .13f - normal * .02f, right, up, normal});
                if ((g.shell_since && now - g.shell_since > 500000000ull) || now - g.since > 1500000000ull)
                    g.align_draw = false;
            }
            g.object.follow(vec(hv.grip.pos), hv.grip.quat);
            const V d = vec(hv.grip.pos) - vec(head.center);
            if (dot(d, forward) > 0)
                g.stow_front = d;
            if (g.mode == Mode::Open && dot(d, forward) < -.15f && d.y > -.95f && d.y < .3f && d.x * d.x + d.z * d.z < .85f * .85f &&
                spatial::length(d - g.stow_front) > .12f) {
                g.mode = Mode::Closing;
                g.shell_since = now;
                g.since = now;
                g.next = 0;
                menu_touch::cancel();
                xr::haptic(owner, .18f, .03f);
            }
        }
    }
    bool acquired = false;
    if (g.mode != Mode::Closing)
        for (int h = 0; h < 2; ++h) {
            const auto hv = xr::hand_view(h);
            if (!vr_device_pose::can_grab(vr_device_pose::Device::Pokedex) || !fresh[h] || !hv.grip.valid || h == g.object.hand())
                continue;
            const V d = g.object.pose().local(vec(hv.grip.pos));
            const bool rim = std::fabs(d.x) < g.width * .5f + .05f && std::fabs(d.y) < g.height * .5f + .05f && std::fabs(d.z) < .10f &&
                             (std::fabs(d.x) > g.screen_width * .43f || std::fabs(d.y) > g.screen_height * .43f || d.z < -.025f);
            if (!rim)
                continue;
            g.object.hold(h, vec(hv.grip.pos), hv.grip.quat, g.object.pose());
            vr_device_pose::grabbed(vr_device_pose::Device::Pokedex, h, g.object);
            g.hand = h;
            g.stow_front = vec(hv.grip.pos) - vec(head.center);
            acquired = true;
            g.align_draw = false;
            xr::haptic(h, .18f, .03f);
            NXLOG_I("vr", "pocket phone: grabbed case with hand %d", h);
            break;
        }
    float opening = g.shell_since ? std::clamp(static_cast<float>(now - g.shell_since) * 1e-9f / .35f, 0.f, 1.f) : 0.f;
    opening = opening * opening * (3 - 2 * opening);
    g.shell = g.mode == Mode::Closing ? 1 - opening : opening;
    const bool home = !vr_menu::active() && menu_touch::phone_home();
    if (home != g.layout_candidate) {
        g.layout_candidate = home;
        g.layout_since = now;
    }
    if (home != g.home && now - g.layout_since > 200000000ull) {
        g.home = home;
        g.armed = false;
    }
    g.width = g.home ? .30f : .46f;
    g.height = g.home ? .42f : .37f;
    g.screen_width = g.home ? .25f : .41f;
    g.screen_height = g.home ? .2777778f : .230625f;
    const auto& pose = g.object.pose();
    g.right = pose.right;
    g.up = pose.up;
    g.normal = pose.normal;
    g.center = pose.origin;
    g.screen = g.center - g.up * .02f + g.normal * .025f;
    g.hover = false;
    if (g.mode != Mode::Open || g.shell < .95f || acquired)
        return;
    int other = -1;
    float best = 100;
    for (int h = 0; h < 2; ++h) {
        if (h == g.object.hand() || !g.tip_valid[h])
            continue;
        const V d = g.tip[h] - g.screen;
        const float x = dot(d, g.right), y = dot(d, g.up), depth = dot(d, g.normal);
        if (std::fabs(x) > g.width * .6f || std::fabs(y) > g.height * .6f)
            continue;
        if (std::fabs(depth) < best) {
            best = std::fabs(depth);
            other = h;
        }
    }
    if (other < 0) {
        g.armed = true;
        return;
    }
    const V d = g.tip[other] - g.screen;
    const float x = dot(d, g.right), y = dot(d, g.up), depth = dot(d, g.normal);
    if (depth > .035f || std::fabs(x) > g.width * .6f || std::fabs(y) > g.height * .6f)
        g.armed = true;
    const bool over = std::fabs(x) < g.screen_width * .5f && std::fabs(y) < g.screen_height * .5f;
    g.hover = over && depth > -.025f && depth < .05f;
    g.hover_x = x;
    g.hover_y = y;
    if (!g.armed || depth < -.025f || depth > .014f || now - g.touched < 250000000ull)
        return;
    const bool back = std::fabs(x) < .045f && y < -g.screen_height * .5f - .015f && y > -g.screen_height * .5f - .052f;
    const bool gear = x > g.screen_width * .5f - .06f && x < g.screen_width * .5f && y > g.screen_height * .5f + .004f &&
                      y < g.screen_height * .5f + .04f;
    if (gear) {
        vr_menu::set_active(!vr_menu::active());
        menu_touch::cancel();
        g.armed = false;
        g.touched = now;
        xr::haptic(other, .15f, .025f);
        return;
    }
    if (vr_menu::active()) {
        if (back) {
            if (g.local_menu)
                finish_local_menu();
            else
                vr_menu::set_active(false);
        } else if (over)
            vr_menu::tap(x / g.screen_width + .5f, .5f - y / g.screen_height);
        if (back || over) {
            g.armed = false;
            g.touched = now;
            xr::haptic(other, .15f, .025f);
        }
        return;
    }
    if (over) {
        const float u = x / g.screen_width + .5f, v = .5f - y / g.screen_height;
        if (menu_touch::request(g.home ? 1200 + u * 720 : u * 1920, g.home ? 280 + v * 800 : v * 1080)) {
            g.armed = false;
            g.touched = now;
            xr::haptic(other, .18f, .025f);
        }
    } else if (back) {
        menu_touch::cancel();
        press(hid::kBtnB, now);
        g.armed = false;
        g.touched = now;
        xr::haptic(other, .15f, .025f);
    }
}
void install(const FeatureInstall&) { (void)vr_tool_mesh::pokedex(); }
void remove() {
    close();
    g = {};
    g_playing = false;
}
} // namespace
bool vr_handset::active() { return g.mode == Mode::Opening || g.mode == Mode::Open || g.mode == Mode::Closing; }
int vr_handset::holding_hand() { return active() ? g.object.hand() : -1; }
void vr_handset::holding_offset(float out[3]) {
    const V offset = g.normal * (-.06f) + g.right * (g.object.hand() ? .04f : -.04f);
    out[0] = offset.x;
    out[1] = offset.y;
    out[2] = offset.z;
}
void vr_handset::stow_for_photo() { close(); g.until = g.pulse = 0; }
bool vr_handset::busy() { return g.mode != Mode::Closed; }
bool vr_handset::captured(int hand) { return hand >= 0 && hand < 2 && (g.owned[hand] || g.mode != Mode::Closed); }
void vr_handset::fingertip(int hand, const float point[3], bool valid) {
    if (hand < 0 || hand > 1)
        return;
    g.tip_valid[hand] = valid;
    if (valid)
        g.tip[hand] = vec(point);
}
void vr_handset::merge_input(uint64_t& buttons, uint64_t& capture) {
    if (vr_menu::active())
        capture = ~uint64_t{0};
    if (g.mode != Mode::Closed)
        capture |= hid::btn(hid::kBtnL) | hid::btn(hid::kBtnR) | hid::btn(hid::kBtnZR) | hid::btn(hid::kBtnZL);
    else
        for (int h = 0; h < 2; ++h)
            if (g.owned[h])
                capture |= hid::btn(h ? hid::kBtnR : hid::kBtnL);
    if (qpc::now_ns() < g.until)
        buttons |= g.pulse;
    buttons |= menu_touch::buttons();
}
void vr_handset::draw(xr::SpatialScene& scene) {
    if (!active() || !g.object.valid())
        return;
    auto point = [](float x, float y, float z) { return g.center + g.right * x + g.up * y + g.normal * z; };
    spatial::MeshWriter writer(scene);
    auto quad = [&](V c, float w, float h, V color, float picture) { writer.quad(c, g.right, g.up, w, h, color, picture); };
    const auto mesh = vr_tool_mesh::pokedex();
    if (mesh.empty())
        quad(g.center, g.width, g.height, {.65f, .015f, .02f}, 0);
    for (size_t i = 0; i + 2 < mesh.size(); i += 3) {
        V p[3];
        for (int j = 0; j < 3; ++j)
            p[j] = point(mesh[i + j].point[0] * g.width, mesh[i + j].point[1] * g.height, mesh[i + j].point[2] * .018f);
        writer.triangle(p[0], p[1], p[2], vec(mesh[i].color));
    }
    // The imported case's raised detail remains behind the glass and a continuous bezel.
    writer.rounded_box(g.screen - g.normal * .003f, g.right, g.up, g.screen_width + .014f, g.screen_height + .014f, .004f, .009f,
                       {.018f, .023f, .03f});
    if (g.shell > .85f) {
        if (vr_menu::active())
            vr_menu::draw(scene, {g.screen + g.normal * .001f, g.right, g.up, g.normal}, g.screen_width, g.screen_height);
        else
            quad(g.screen, g.screen_width, g.screen_height, {1, 1, 1}, 1);
    }
    const V gear = g.screen + g.right * (g.screen_width * .5f - .028f) + g.up * (g.screen_height * .5f + .018f) + g.normal * .005f;
    writer.rounded_box(gear, g.right, g.up, .05f, .028f, .004f, .006f, {.015f, .12f, .18f});
    vr_widgets::text(scene, gear - g.right * .014f + g.up * .008f + g.normal * .003f, g.right, g.up, .0022f, "VR", {.25f, .9f, 1});
    float* r = scene.picture_rect;
    const float scale = static_cast<float>(settings::get_double(settings::Key::VrHudScale));
    const float cx = g.home ? 1200.f / 1920 : 0, cy = g.home ? 280.f / 1080 : 0, cw = g.home ? 720.f / 1920 : 1,
                ch = g.home ? 800.f / 1080 : 1;
    r[0] = .5f + (cx - .5f) * scale;
    r[1] = .5f + (cy - .5f) * .5625f * scale;
    r[2] = cw * scale;
    r[3] = ch * .5625f * scale;
    // A physical back key stays available on pages that have no selectable back
    // pane.
    const V back = g.screen - g.up * (g.screen_height * .5f + .033f);
    writer.rounded_box(back, g.right, g.up, .065f, .022f, .004f, .011f, {.025f, .03f, .04f});
    writer.rounded_box(back + g.normal * .003f, g.right, g.up, .026f, .003f, 0, .0015f, {.72f, .78f, .8f});
    const float angle = g.shell * 2.65f, lid_height = g.screen_height + .03f;
    const V lid_up = g.up * std::cos(angle) - g.normal * std::sin(angle), lid_normal = cross(g.right, lid_up);
    const V hinge = g.screen + g.up * (lid_height * .5f) + g.normal * .009f, lid = hinge - lid_up * (lid_height * .5f);
    writer.rounded_box(hinge, g.right, g.up, .075f, .012f, .014f, .006f, {.025f, .03f, .04f});
    writer.rounded_box(lid, g.right, lid_up, g.screen_width + .025f, lid_height, .009f, .014f, {.62f, .016f, .025f});
    writer.rounded_box(lid - lid_normal * .005f, g.right, lid_up, g.screen_width + .007f, lid_height - .018f, 0, .008f, {.75f, .78f, .74f});
    writer.rounded_box(lid + lid_normal * .006f, g.right, lid_up, .048f, .048f, .002f, .024f, {.025f, .03f, .04f});
    writer.rounded_box(lid + lid_normal * .008f, g.right, lid_up, .030f, .030f, 0, .015f, {.9f, .92f, .88f});
    if (g.hover)
        quad(g.screen + g.right * g.hover_x + g.up * g.hover_y + g.normal * .003f, .007f, .007f, {.2f, .8f, 1}, 0);
}
const Feature kVrHandsetFeature = {
    .name = "vr_handset", .install = &install, .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
