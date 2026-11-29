// SPDX-License-Identifier: GPL-3.0-or-later
// A held camera during free play. Its auxiliary render never owns locomotion or the headset eyes.
#include "render/pkp_vr_photo.h"
#include "core/pkp_settings.h"
#include "render/pkp_vr_camera.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "render/pkp_vr_camera_model.h"
#include "render/pkp_vr_handset.h"
#include <chrono>
#include <filesystem>
namespace nxrt::games::pkp {
namespace {
using namespace spatial;
struct State {
    uint64_t epoch = 0, since = 0, checked = 0, requested = 0;
    bool active = false, trigger_was[2] = {}, grip_was = false, stowing = false;
    int hand = 1;
    Grabbable camera;
    std::filesystem::path pending;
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
void capture() {
    if (!g.pending.empty() || g.stowing)
        return;
    std::error_code ec;
    const auto folder = std::filesystem::current_path(ec) / "vr-photos";
    if (ec)
        return;
    std::filesystem::create_directories(folder, ec);
    if (ec)
        return;
    const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const auto path = folder / ("Camera-" + std::to_string(stamp) + ".png");
    if (xr::request_picture_shot(path.string().c_str())) {
        g.pending = path;
        g.requested = qpc::now_ns();
        g.checked = 0;
        xr::haptic(g.hand, .28f, .035f);
        NXLOG_I("vr", "walking camera: shutter requested");
    }
}
void frame(::Ctx*) {
    const auto now = qpc::now_ns();
    if (!g.pending.empty() && now - g.checked > 250000000ull) {
        g.checked = now;
        std::error_code ec;
        if (std::filesystem::file_size(g.pending, ec) > 0 && !ec) {
            NXLOG_I("vr", "camera photo saved: %s", g.pending.string().c_str());
            notices::post("vr-photo", "Camera photo saved in vr-photos.", 3);
            g.pending.clear();
        } else if (now - g.requested > 5000000000ull) {
            g.pending.clear();
            notices::post("vr-photo", "Photo capture timed out; try again.", 3);
        }
    }
    if (g.stowing && g.pending.empty())
        vr_photo::end();
    if (!g.active)
        return;
    const auto head = xr::head_view();
    const auto hv = xr::hand_view(g.hand);
    if (!xr::running() || !head.valid || head.reference_epoch != g.epoch || !settings::get_bool(settings::Key::VrFirstPerson) ||
        !settings::get_bool(settings::Key::VrBackpack) || vr_handset::busy() || vr_inventory::busy() || !vr_camera::follows_player()) {
        vr_photo::end(true);
        return;
    }
    if (hv.grip.valid) {
        if (now - g.since < 500000000ull)
            g.camera.hold(g.hand, vec(hv.grip.pos), hv.grip.quat, initial(hv, head, g.hand));
        g.camera.follow(vec(hv.grip.pos), hv.grip.quat);
        auto d = vec(hv.grip.pos) - vec(head.center), forward = rotate(head.quat, {0, 0, -1});
        forward.y = 0;
        const bool grip = hv.squeeze > .5f;
        if (grip && !g.grip_was && dot(d, norm(forward)) < -.15f && d.y > -.9f && d.y < .3f && now - g.since > 600000000ull) {
            vr_photo::end();
            xr::haptic(g.hand, .18f, .03f);
            return;
        }
        g.grip_was = grip;
    }
    for (int h = 0; h < 2; ++h) {
        const bool trigger = xr::hand_view(h).trigger > .6f;
        if (trigger && !g.trigger_was[h] && now - g.since > 350000000ull)
            capture();
        g.trigger_was[h] = trigger;
    }
}
void remove() {
    vr_photo::end(true);
    g = {};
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
    g.stowing = false;
    g.grip_was = hv.squeeze > .5f;
    for (int h = 0; h < 2; ++h)
        g.trigger_was[h] = xr::hand_view(h).trigger > .6f;
    g.camera.hold(hand, vec(hv.grip.pos), hv.grip.quat, initial(hv, head, hand));
    xr::set_picture_camera(true);
    notices::post("vr-camera", "Camera: walk normally; aim with your hand and squeeze trigger. X puts it away.", 4);
    NXLOG_I("vr", "walking camera: drawn in hand %d", hand);
    return true;
}
void vr_photo::end(bool force) {
    if (!force && !g.pending.empty()) {
        g.stowing = true;
        return;
    }
    if (force && xr::cancel_picture_shot())
        g.pending.clear();
    if (g.active)
        NXLOG_I("vr", "walking camera: stowed");
    g.active = false;
    g.stowing = false;
    g.camera.clear();
    xr::set_picture_camera(false);
}
bool vr_photo::active() { return g.active; }
int vr_photo::holding_hand() { return active() ? g.hand : -1; }
bool vr_photo::view(xr::EyeView& eye) {
    if (!g.camera.valid())
        return false;
    const auto& p = g.camera.pose();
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
    if (!active() || !g.camera.valid())
        return;
    vr_camera_model::draw(scene, g.camera.pose(), g.hand);
    scene.external_picture = true;
    scene.picture_rect[0] = scene.picture_rect[1] = 0;
    scene.picture_rect[2] = scene.picture_rect[3] = 1;
}
void vr_photo::merge_input(uint64_t&, uint64_t& capture) {
    if (active())
        capture |= hid::btn(hid::kBtnL) | hid::btn(hid::kBtnR) | hid::btn(hid::kBtnZR) | hid::btn(hid::kBtnZL);
}
const Feature kVrPhotoFeature = {.name = "vr_photo", .remove = &remove, .game_frame = &frame};
} // namespace nxrt::games::pkp
