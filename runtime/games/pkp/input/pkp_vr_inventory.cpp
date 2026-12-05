// SPDX-License-Identifier: GPL-3.0-or-later
// A single back-reach bag. Its native item slots remain authoritative; the
// camera is another choice beside them.
#include "input/pkp_vr_inventory.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_device_pose.h"
#include "input/pkp_vr_feeding.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "nxrt/spatial_grab.h"
#include "nxrt/xr.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_hands.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_photo.h"
#include "render/pkp_vr_tool_mesh.h"
#include "ui/pkp_menu.h"
#include "ui/pkp_menu_touch.h"
#include <algorithm>
#include <atomic>
#include <cmath>
namespace nxrt::games::pkp {
namespace {
enum class Mode { Closed, Drawing, Bag, CameraWait };
struct State {
    Mode mode = Mode::Closed;
    bool owned[2] = {}, grip[2] = {}, camera_key_was = false, seen_menu = false, camera_shortcut = false;
    int hand = 0;
    bool tip_valid[2] = {}, grab_was[2] = {}, trigger_was[2] = {};
    spatial::Grabbable object;
    bool align_draw = false;
    spatial::Vec3 stow_front;
    spatial::Vec3 tip[2];
    float forward_x = 0, forward_z = -1;
    uint64_t open_since = 0, since = 0, pulse_until = 0, buttons = 0, epoch = 0;
    vr_inventory::Panel panel;
} g;
std::atomic<bool> g_playing{false};
void press(hid::NpadButtonBit button, uint64_t now) {
    g.buttons = hid::btn(button);
    g.pulse_until = now + 100000000ull;
}
void close() {
    if (g.mode != Mode::Closed)
        NXLOG_I("vr", "back bag: closed from mode %d", static_cast<int>(g.mode));
    menu_touch::set_bag_active(false);
    g.mode = Mode::Closed;
    g.camera_shortcut = false;
    g.panel = {};
    g.object.clear();
    g.align_draw = false;
    g.open_since = 0;
    xr::attach_panel(-1, 0);
}
void frame(bool playing, double, play::GameFrame*) { g_playing = playing; }
void game_frame(::Ctx*) {
    const auto head = xr::head_view();
    const auto left = xr::hand_view(0), right = xr::hand_view(1);
    const uint64_t now = qpc::now_ns();
    if (!xr::running() || !head.valid || !settings::get_bool(settings::Key::VrBackpack) ||
        !settings::get_bool(settings::Key::VrFirstPerson)) {
        close();
        g.owned[0] = g.owned[1] = false;
        return;
    }
    if (g.epoch != head.reference_epoch) {
        close();
        g.epoch = head.reference_epoch;
    }
    const float* q = head.quat;
    float fx = -2 * (q[0] * q[2] + q[3] * q[1]), fz = 2 * (q[0] * q[0] + q[1] * q[1]) - 1;
    const float len = std::sqrt(fx * fx + fz * fz);
    if (len >= .15f) {
        fx /= len;
        fz /= len;
        g.forward_x = fx;
        g.forward_z = fz;
    } else {
        fx = g.forward_x;
        fz = g.forward_z;
    }
    bool behind[2] = {}, fresh[2] = {};
    for (int h = 0; h < 2; ++h) {
        const auto& hv = h ? right : left;
        if (!hv.grip.valid) {
            g.owned[h] = g.grip[h] = false;
            continue;
        }
        const float dx = hv.grip.pos[0] - head.center[0], dy = hv.grip.pos[1] - head.center[1], dz = hv.grip.pos[2] - head.center[2];
        behind[h] = !vr_feeding::captured(h) && !vr_hands::tool_active(h) && !vr_handset::captured(h) &&
                    dx * fx + dz * fz < -.08f && dy > -.7f && dy < .3f && dx * dx + dz * dz < .85f * .85f;
        const bool held = hv.squeeze > .5f;
        fresh[h] = held && !g.grip[h];
        // An unarmed reach owns the next squeeze before tool processing. An enabled tool owns its turn-off edge.
        if (behind[h])
            g.owned[h] = true;
        else if (!held)
            g.owned[h] = false;
        if (held && !g.grip[h] && behind[h]) {
            if (g.mode == Mode::Closed && !vr_photo::active() && g_playing && !menu_has_selection()) {
                g.mode = Mode::Drawing;
                NXLOG_I("vr", "back bag: drawing from hand %d", h);
                g.hand = h;
                g.since = now;
                xr::haptic(h, .18f, .03f);
            }
        }
        g.grip[h] = held;
    }
    g.camera_shortcut = g.mode == Mode::Closed &&
        (vr_photo::active() || (g_playing && vr_camera::follows_player() && !menu_has_selection())) && !vr_handset::busy();
    const bool camera_key = (xr::raw_buttons() & hid::btn(hid::kBtnX)) != 0;
    if (camera_key && !g.camera_key_was && g.camera_shortcut) {
        if (g.mode == Mode::Closed) {
            if (vr_photo::active())
                vr_photo::end();
            else
                vr_photo::begin(right.grip.valid ? 1 : 0);
        }
    }
    g.camera_key_was = camera_key;
    const auto& holding = g.hand ? right : left;
    if (g.mode == Mode::Drawing) {
        if (!holding.grip.valid || now - g.since > 3000000000ull)
            close();
        else if (!behind[g.hand]) {
            press(hid::kBtnX, now);
            g.mode = Mode::Bag;
            g.align_draw = true;
            const spatial::Vec3 normal{-fx, 0, -fz};
            const spatial::RigidPose pose{
                spatial::vec(holding.grip.pos) + spatial::Vec3{0, .02f, 0} - normal * .08f, {-fz, 0, fx}, {0, 1, 0}, normal};
            g.object.hold(
                g.hand, spatial::vec(holding.grip.pos), holding.grip.quat,
                vr_device_pose::initial(vr_device_pose::Device::Bag, g.hand, spatial::vec(holding.grip.pos), holding.grip.quat, pose));
            g.align_draw = !vr_device_pose::available(vr_device_pose::Device::Bag, g.hand);
            g.stow_front = spatial::vec(holding.grip.pos) - spatial::vec(head.center);
            NXLOG_I("vr", "back bag: opening native inventory");
            g.since = now;
            g.seen_menu = false;
            g.open_since = 0;
            notices::post("vr-bag",
                          "Bag: point and pull trigger, or reach in and grip an item. Choose Take Out in its menu. Grip away from the bag to change pages.",
                          5);
        } else if (!g.grip[g.hand])
            close();
    }
    g.panel = {};
    if (g.mode == Mode::Bag && g.object.valid()) {
        vr_device_pose::prepare(vr_device_pose::Device::Bag, g.object);
        int owner = g.object.hand();
        if (owner >= 0) {
            const auto hv = xr::hand_view(owner);
            if (!hv.grip.valid || hv.squeeze < .35f) {
                g.object.release();
                g.align_draw = false;
                NXLOG_I("vr", "back bag: released in place");
            } else {
                if (g.align_draw) {
                    const auto normal = spatial::norm(spatial::vec(head.center) - (spatial::vec(hv.grip.pos) + spatial::Vec3{0, .12f, 0}));
                    const auto right = spatial::norm(spatial::cross({0, 1, 0}, normal));
                    const auto up = spatial::cross(normal, right);
                    const spatial::RigidPose pose{spatial::vec(hv.grip.pos) + up * .02f - normal * .08f, right, up, normal};
                    g.object.hold(owner, spatial::vec(hv.grip.pos), hv.grip.quat, pose);
                    if ((g.open_since && now - g.open_since > 500000000ull) || now - g.since > 1500000000ull)
                        g.align_draw = false;
                }
                g.object.follow(spatial::vec(hv.grip.pos), hv.grip.quat);
                const auto d = spatial::vec(hv.grip.pos) - spatial::vec(head.center);
                if (d.x * fx + d.z * fz > 0)
                    g.stow_front = d;
                if (behind[owner] && spatial::length(d - g.stow_front) > .12f) {
                    press(hid::kBtnB, now);
                    close();
                    xr::haptic(owner, .18f, .03f);
                    return;
                }
            }
        }
        const auto& camera_pose = g.object.pose();
        const auto camera_center =
            camera_pose.origin + camera_pose.normal * .18f + camera_pose.up * .17f + camera_pose.right * (g.panel.width * .5f + .09f);
        for (int h = 0; h < 2; ++h) {
            if (h == g.object.hand())
                continue;
            const auto hv = xr::hand_view(h);
            if (hv.grip.valid && fresh[h] && spatial::length(spatial::vec(hv.grip.pos) - camera_center) < .13f && g.open_since &&
                now - g.open_since > 300000000ull) {
                press(hid::kBtnB, now);
                g.mode = Mode::CameraWait;
                g.hand = h;
                g.since = now;
                g.panel = {};
                xr::haptic(h, .25f, .04f);
                NXLOG_I("vr", "back bag: physical camera grabbed with hand %d", h);
                return;
            }
        }
        bool acquired[2] = {};
        for (int h = 0; h < 2; ++h) {
            const auto hv = xr::hand_view(h);
            if (!vr_device_pose::can_grab(vr_device_pose::Device::Bag) || !fresh[h] || !hv.grip.valid || h == g.object.hand())
                continue;
            const auto d = g.object.pose().local(spatial::vec(hv.grip.pos));
            // Keep the front item opening free for an equip grip; its back and the
            // case edges remain available for moving the bag itself.
            const bool item_opening = std::fabs(d.x) < g.panel.width * .5f + .015f && d.y > .17f - g.panel.height * .5f - .015f &&
                                      d.y < .17f + g.panel.height * .5f + .015f && d.z > .04f;
            const bool frame = std::fabs(d.x) < .50f && d.y > -.45f && d.y < .55f && std::fabs(d.z) < .25f && !item_opening;
            if (!frame)
                continue;
            g.object.hold(h, spatial::vec(hv.grip.pos), hv.grip.quat, g.object.pose());
            vr_device_pose::grabbed(vr_device_pose::Device::Bag, h, g.object);
            g.hand = h;
            g.stow_front = spatial::vec(hv.grip.pos) - spatial::vec(head.center);
            acquired[h] = true;
            g.align_draw = false;
            xr::haptic(h, .18f, .03f);
            NXLOG_I("vr", "back bag: grabbed frame with hand %d", h);
            break;
        }
        if (menu_has_selection()) {
            if (!g.seen_menu)
                g.open_since = now;
            g.seen_menu = true;
        } else if ((g.seen_menu && now - g.since > 400000000ull) || (!g.seen_menu && now - g.since > 2000000000ull)) {
            close();
            return;
        }
        g.panel.active = true;
        menu_touch::set_bag_active(g.seen_menu && g.open_since && now - g.open_since > 100000000ull);
        g.panel.hand = g.object.hand();
        g.panel.open = g.open_since ? std::clamp(static_cast<float>(now - g.open_since) * 1e-9f / .32f, 0.f, 1.f) : 0;
        g.panel.open = g.panel.open * g.panel.open * (3 - 2 * g.panel.open);
        const auto& pose = g.object.pose();
        const auto center = pose.origin + pose.normal * .18f + pose.up * .17f;
        const float body[] = {pose.origin.x, pose.origin.y, pose.origin.z};
        const float cp[] = {center.x, center.y, center.z};
        const float rp[] = {pose.right.x, pose.right.y, pose.right.z};
        const float up[] = {pose.up.x, pose.up.y, pose.up.z};
        std::copy_n(body, 3, g.panel.bag_center);
        std::copy_n(cp, 3, g.panel.center);
        std::copy_n(rp, 3, g.panel.right);
        std::copy_n(up, 3, g.panel.up);
        menu_touch::Target targets[64];
        const auto target_count = menu_touch::targets(targets, std::size(targets));
        for (int h = 0; h < 2; ++h) {
            const auto hv = xr::hand_view(h);
            const bool trigger = hv.trigger > .6f, grabbing = hv.squeeze > .6f;
            bool item_contact = false;
            if (h != g.object.hand() && !acquired[h] && hv.grip.valid && hv.grip.reference_epoch == head.reference_epoch &&
                g.panel.open > .9f) {
                float side = 0, y = 0;
                bool touching = false, pointing = false, camera = false;
                // The fingertip curls away during a grip; the palm stays in the
                // same slot. Accept either position within the bag's opening.
                const spatial::Vec3 contacts[] = {g.tip[h], spatial::vec(hv.grip.pos)};
                for (int contact = 0; contact < 2; ++contact) {
                    if (contact == 0 && !g.tip_valid[h]) continue;
                    const auto d = contacts[contact] - center;
                    side = spatial::dot(d, pose.right);
                    y = spatial::dot(d, pose.up);
                    const float depth = spatial::dot(d, pose.normal);
                    if (std::fabs(side) < g.panel.width * .5f && std::fabs(y) < g.panel.height * .5f && depth > -.10f && depth < .12f) {
                        touching = true;
                        break;
                    }
                }
                spatial::Vec3 ray_from{}, ray_hit{};
                if (!touching && hv.aim.valid && hv.aim.reference_epoch == head.reference_epoch) {
                    ray_from = spatial::vec(hv.aim.pos);
                    const auto ray = spatial::rotate(hv.aim.quat, {0, 0, -1});
                    const float denom = spatial::dot(ray, pose.normal);
                    if (std::fabs(denom) > .01f) {
                        const float t = spatial::dot(center - ray_from, pose.normal) / denom;
                        ray_hit = ray_from + ray * t;
                        const auto d = ray_hit - center;
                        side = spatial::dot(d, pose.right);
                        y = spatial::dot(d, pose.up);
                        pointing = t > .02f && t < 2.5f && std::fabs(side) < g.panel.width * .5f && std::fabs(y) < g.panel.height * .5f;
                        camera = t > .02f && t < 2.5f && side > g.panel.width * .5f + .03f &&
                                 side < g.panel.width * .5f + .15f && std::fabs(y) < .065f;
                    }
                }
                const float x = (side / g.panel.width + .5f) * 1920.f, canvas_y = (.5f - y / g.panel.height) * 1080.f;
                const menu_touch::Target* target = nullptr;
                float best = 1e30f;
                if (touching || pointing)
                    for (size_t i = 0; i < target_count; ++i) {
                        const auto& t = targets[i];
                        if (x < t.x0 || x > t.x1 || canvas_y < t.y0 || canvas_y > t.y1) continue;
                        const float dx = x - (t.x0 + t.x1) * .5f, dy = canvas_y - (t.y0 + t.y1) * .5f;
                        const float distance = dx * dx + dy * dy;
                        if (distance < best) { target = &t; best = distance; }
                    }
                item_contact = touching || pointing || camera;
                if (target) {
                    g.panel.item_hover = g.panel.hovered = true;
                    g.panel.hover[0] = target->x0 / 1920.f;
                    g.panel.hover[1] = target->y0 / 1080.f;
                    g.panel.hover[2] = (target->x1 - target->x0) / 1920.f;
                    g.panel.hover[3] = (target->y1 - target->y0) / 1080.f;
                    if ((trigger && !g.trigger_was[h]) || (touching && grabbing && !g.grab_was[h])) {
                        if (menu_touch::request((target->x0 + target->x1) * .5f, (target->y0 + target->y1) * .5f, target->identity)) {
                            vr_feeding::bag_pick(h);
                            xr::haptic(h, .25f, .04f);
                        }
                    }
                }
                if (pointing || camera) {
                    g.panel.pointing = true;
                    const float from[] = {ray_from.x, ray_from.y, ray_from.z}, to[] = {ray_hit.x, ray_hit.y, ray_hit.z};
                    std::copy_n(from, 3, g.panel.pointer_from);
                    std::copy_n(to, 3, g.panel.pointer_to);
                }
                g.panel.camera_hover |= camera;
                if (camera && trigger && !g.trigger_was[h]) {
                    press(hid::kBtnB, now);
                    g.mode = Mode::CameraWait;
                    g.hand = h;
                    g.since = now;
                    xr::haptic(h, .25f, .04f);
                    NXLOG_I("vr", "back bag: camera tile selected");
                }
            }
            // The bag captures L/R to reserve spatial grips, so explicitly route
            // an otherwise unused fresh grip back to the native page controls.
            // Contact grips remain exclusive to equipping, moving or camera use.
            if (hv.grip.valid && fresh[h] && h != g.object.hand() && !acquired[h] && !item_contact && g.panel.open > .9f &&
                now >= g.pulse_until)
                press(h ? hid::kBtnR : hid::kBtnL, now);
            g.grab_was[h] = grabbing;
            g.trigger_was[h] = trigger;
        }
    }
    if (g.mode == Mode::CameraWait && now - g.since > 350000000ull && g_playing && !menu_has_selection()) {
        // Let the clean world replace the bag image before keeping it as the photo
        // backdrop.
        const int hand = g.hand;
        close();
        if (!vr_photo::begin(hand))
            notices::post("vr-camera", "Bring the camera hand forward and try again.", 3);
    }
    if (g.mode == Mode::CameraWait && now - g.since > 2000000000ull)
        close();
}
void install(const FeatureInstall& in) {
    (void)vr_tool_mesh::backpack();
    (void)vr_tool_mesh::backpack_flap();
}
void remove() {
    close();
    g = {};
    g_playing = false;
}
} // namespace
bool vr_inventory::captured(int hand) { return hand >= 0 && hand < 2 && (g.owned[hand] || g.mode != Mode::Closed); }
void vr_inventory::fingertip(int hand, const float point[3], bool valid) {
    if (hand < 0 || hand > 1)
        return;
    g.tip_valid[hand] = valid;
    if (valid)
        g.tip[hand] = spatial::vec(point);
}
bool vr_inventory::busy() { return g.mode != Mode::Closed; }
bool vr_inventory::hide_models() { return g.mode == Mode::CameraWait; }
vr_inventory::Panel vr_inventory::panel() { return g.panel; }
void vr_inventory::merge_input(uint64_t& buttons, uint64_t& capture) {
    if (g.mode == Mode::Bag)
        buttons |= menu_touch::buttons();
    if (g.camera_shortcut || vr_photo::active())
        capture |= hid::btn(hid::kBtnX);
    for (int h = 0; h < 2; ++h)
        if (captured(h))
            capture |= hid::btn(h ? hid::kBtnR : hid::kBtnL);
    if (g.mode != Mode::Closed)
        capture |= hid::btn(hid::kBtnZR) | hid::btn(hid::kBtnZL);
    if (qpc::now_ns() < g.pulse_until)
        buttons |= g.buttons;
}
const Feature kVrInventoryFeature = {
    .name = "vr_inventory", .install = &install, .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
