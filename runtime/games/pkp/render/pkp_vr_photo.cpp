// SPDX-License-Identifier: GPL-3.0-or-later
// Tracked native Photo Mode: game shutter, album and objectives remain authoritative.
#include "render/pkp_vr_photo.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_device_pose.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_camera_model.h"
#include "render/pkp_vr_handset.h"
#include <atomic>
namespace nxrt::games::pkp {
namespace {
using namespace spatial;
struct State {
    uint64_t base = 0, epoch = 0, since = 0, pulse_until = 0, buttons = 0;
    std::atomic<uint64_t> shot_ns{0};
    bool stowing = false, closing = false;
    uint64_t close_since = 0;
    bool native_was = false, native_pending = false;
    RigidPose exposure;
    bool active = false, ready = false, trigger_was[2] = {}, grip_was = false, grab_was[2] = {};
    int hand = 1;
    Grabbable camera;
} g;
RigidPose initial(const xr::HandView& hv, const xr::EyeView& head, int hand) {
    const Vec3 normal = norm(vec(head.center) - (vec(hv.grip.pos) + Vec3{0, .1f, 0}));
    Vec3 right = cross({0, 1, 0}, normal);
    if (length(right) < .1f)
        right = cross(rotate(head.quat, {0, 0, -1}), normal);
    right = norm(right);
    const Vec3 up = cross(normal, right);
    return {vec(hv.grip.pos) + right * (hand ? -.17f : .17f) + up * .07f, right, up, normal};
}
void press(hid::NpadButtonBit key) {
    g.buttons = hid::btn(key);
    g.pulse_until = qpc::now_ns() + 100000000ull;
}
bool native_photo() {
    const uint64_t manager = guest::deref(g.base + layout::kCameraManager);
    return guest::ok(manager, layout::kActiveCameraIndex + 1) && guest::rd<int8_t>(manager + layout::kActiveCameraIndex) == 3;
}
void frame(::Ctx*) {
    const auto now = qpc::now_ns();
    const uint64_t shot = g.shot_ns.load();
    if (shot && now - shot > 2000000000ull) {
        g.shot_ns.store(0);
        NXLOG_W("vr", "native camera: capture readback did not arrive within two seconds");
    }
    if (g.stowing && !g.shot_ns.load())
        vr_photo::end();
    const bool native_now = native_photo(), entered = native_now && !g.native_was;
    g.native_was = native_now;
    if (entered) g.native_pending = true;
    if (!native_now) g.native_pending = false;
    if (!g.active) {
        // Photo Mode can also be entered from the normal menu or both-stick shortcut.
        // Wait for a genuine native entry; ending the physical camera must not reopen it.
        if (g.native_pending && xr::running() && settings::get_bool(settings::Key::VrFirstPerson) &&
            !vr_inventory::busy()) {
            vr_handset::stow_for_photo();
            const int hand = xr::hand_view(1).grip.valid ? 1 : 0;
            vr_photo::begin(hand);
        }
        return;
    }
    if (g.closing) {
        if (!native_photo() || now - g.close_since > 2000000000ull)
            vr_photo::end(true);
        return;
    }
    const auto head = xr::head_view();
    if (!xr::running() || !head.valid || head.reference_epoch != g.epoch || !settings::get_bool(settings::Key::VrFirstPerson) ||
        vr_handset::busy() || vr_inventory::busy() || (g.ready && !native_photo())) {
        vr_photo::end(true);
        return;
    }
    if (native_photo())
        g.ready = true;
    if (!g.ready && now - g.since > 3000000000ull) {
        vr_photo::end(true);
        notices::post("vr-camera", "Photo Mode could not open. Close the current menu and try X again.", 4);
        return;
    }
    vr_device_pose::prepare(vr_device_pose::Device::Camera, g.camera);
    for (int h = 0; h < 2; ++h) {
        const auto hand = xr::hand_view(h);
        const bool grip = hand.squeeze > .6f;
        const auto d = g.camera.pose().local(vec(hand.grip.pos));
        if (hand.grip.valid && grip && !g.grab_was[h] && h != g.camera.hand() && vr_device_pose::can_grab(vr_device_pose::Device::Camera) &&
            std::fabs(d.x) < .29f && std::fabs(d.y) < .17f && std::fabs(d.z) < .17f) {
            g.camera.hold(h, vec(hand.grip.pos), hand.grip.quat, g.camera.pose());
            g.hand = h;
            vr_device_pose::grabbed(vr_device_pose::Device::Camera, h, g.camera);
            xr::haptic(h, .15f, .025f);
        }
        g.grab_was[h] = grip;
    }
    const auto owner = xr::hand_view(g.hand);
    if (owner.grip.valid && g.camera.hand() >= 0) {
        g.camera.follow(vec(owner.grip.pos), owner.grip.quat);
        auto d = vec(owner.grip.pos) - vec(head.center), forward = rotate(head.quat, {0, 0, -1});
        forward.y = 0;
        const bool grip = owner.squeeze > .5f;
        if (grip && !g.grip_was && dot(d, norm(forward)) < -.15f && d.y > -.9f && d.y < .3f && now - g.since > 600000000ull) {
            vr_photo::end();
            xr::haptic(g.hand, .18f, .03f);
            return;
        }
        if (!grip && g.grip_was && now - g.since > 500000000ull)
            g.camera.release();
        g.grip_was = grip;
    }
    for (int h = 0; h < 2; ++h) {
        const bool trigger = xr::hand_view(h).trigger > .6f;
        if (trigger && !g.trigger_was[h] && !g.stowing && !g.shot_ns.load() && g.ready && now - g.since > 600000000ull) {
            g.exposure = g.camera.pose();
            g.shot_ns.store(now);
            press(hid::kBtnA);
            xr::haptic(g.hand, .28f, .035f);
            NXLOG_I("vr", "native camera: shutter pressed");
        }
        g.trigger_was[h] = trigger;
    }
}
void install(const FeatureInstall& in) { g.base = in.base; g.native_was = g.native_pending = false; }
void remove() {
    vr_photo::end(true);
    g.base = g.pulse_until = g.buttons = 0;
}
} // namespace
bool vr_photo::begin(int hand) {
    auto hv = xr::hand_view(hand);
    const auto head = xr::head_view();
    if (!hv.grip.valid || !head.valid)
        return false;
    g.hand = hand;
    g.epoch = head.reference_epoch;
    g.since = qpc::now_ns();
    g.active = true;
    g.native_pending = false;
    g.stowing = g.closing = false;
    g.ready = native_photo();
    g.grip_was = hv.squeeze > .5f;
    for (int h = 0; h < 2; ++h)
        g.trigger_was[h] = xr::hand_view(h).trigger > .6f;
    g.camera.hold(hand, vec(hv.grip.pos), hv.grip.quat,
                  vr_device_pose::initial(vr_device_pose::Device::Camera, hand, vec(hv.grip.pos), hv.grip.quat, initial(hv, head, hand)));
    g.grip_was = hv.squeeze > .5f;
    xr::set_picture_camera(true);
    if (!g.ready)
        press(hid::kBtnMinus);
    notices::post("vr-camera", "Game camera: trigger takes an album photo; X puts it away. Native Photo Mode pauses walking.", 5);
    NXLOG_I("vr", "native camera: drawn in hand %d", hand);
    return true;
}
void vr_photo::end(bool force) {
    g.native_pending = false;
    if (!force && g.shot_ns.load()) {
        g.stowing = true;
        return;
    }
    g.stowing = false;
    g.shot_ns.store(0);
    if (!force && g.active && native_photo()) {
        if (!g.closing) {
            g.closing = true;
            g.close_since = qpc::now_ns();
            press(hid::kBtnB);
            xr::set_picture_camera(false);
        }
        return;
    }
    g.closing = false;
    if (g.active && native_photo())
        press(hid::kBtnB);
    if (g.active)
        NXLOG_I("vr", "native camera: stowed");
    g.active = false;
    g.ready = false;
    g.camera.clear();
    xr::set_picture_camera(false);
}
bool vr_photo::active() { return g.active; }
bool vr_photo::taking_photo() { return g.shot_ns.load() != 0; }
void vr_photo::readback_recorded(uint32_t width, uint32_t height) {
    // The native album captures use two fixed 1080p textures; thumbnails and scene probes do not finish a shutter.
    if (width != 1920 || height != 1080)
        return;
    if (const uint64_t start = g.shot_ns.exchange(0))
        NXLOG_I("vr", "native camera: album capture recorded after %.1f ms", (qpc::now_ns() - start) * 1e-6);
}
int vr_photo::holding_hand() { return active() ? g.camera.hand() : -1; }
bool vr_photo::view(xr::EyeView& eye) {
    if (!g.camera.valid())
        return false;
    const auto& p = taking_photo() ? g.exposure : g.camera.pose();
    const auto origin = p.origin - p.normal * .12f;
    eye.pos[0] = origin.x;
    eye.pos[1] = origin.y;
    eye.pos[2] = origin.z;
    orientation(p.right, p.up, p.normal, eye.quat);
    eye.tan_left = -.8f;
    eye.tan_right = .8f;
    eye.tan_up = .45f;
    eye.tan_down = -.45f;
    return true;
}
void vr_photo::draw(xr::SpatialScene& scene) {
    if (!active() || g.closing || !g.camera.valid())
        return;
    vr_camera_model::draw(scene, g.camera.pose(), g.hand);
    scene.external_picture = true;
    scene.picture_rect[0] = scene.picture_rect[1] = 0;
    scene.picture_rect[2] = scene.picture_rect[3] = 1;
}
void vr_photo::merge_input(uint64_t& buttons, uint64_t& capture) {
    if (active())
        capture |= hid::btn(hid::kBtnL) | hid::btn(hid::kBtnR) | hid::btn(hid::kBtnZR) | hid::btn(hid::kBtnZL);
    if (qpc::now_ns() < g.pulse_until)
        buttons |= g.buttons;
}
const Feature kVrPhotoFeature = {.name = "vr_photo", .install = &install, .remove = &remove, .game_frame = &frame};
} // namespace nxrt::games::pkp
