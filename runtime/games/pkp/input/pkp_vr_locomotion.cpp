// SPDX-License-Identifier: GPL-3.0-or-later
#include "input/pkp_vr_locomotion.h"
#include "core/pkp_guest.h"
#include "core/pkp_settings.h"
#include "input/pkp_play_internal.h"
#include "nxrt/xr.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_camera.h"
#include "ui/pkp_menu.h"
#include <atomic>
#include <cmath>
namespace nxrt::games::pkp::vr_locomotion {
namespace {
struct State {
    std::atomic<float> applied{0};
} g;
float wrap(float a) { return std::atan2(std::sin(a), std::cos(a)); }
int turn(::Ctx* c, uint64_t, void*) {
    using namespace play_detail;
    if (!xr::running())
        return 0;
    const uint64_t camera = c->x[19];
    if (!guest::ok(camera, kCamIdle + 4) || guest::rd<int8_t>(camera + kCamPlayer) != 0)
        return 0;
    // The emitted site is after the native stick load, before its dead zone and
    // yaw integration. Scale only a live XR stick above that same threshold.
    const auto pad = xr::pad();
    const float stick = c->v[0].f[0];
    if (pad.active && std::abs(pad.rx) > 8192 && std::isfinite(stick) && std::fabs(stick) > .25f)
        c->v[0].f[0] = stick * static_cast<float>(settings::get_double(settings::Key::VrTurnSpeed));
    const bool native_heading =
        settings::get_bool(settings::Key::VrFirstPerson) && settings::get_bool(settings::Key::VrHeadSteering) && !vr_avatar::swimming();
    if (!native_heading) {
        // Restore the ordinary native basis when leaving this locomotion mode.
        const float previous = g.applied.exchange(0);
        if (previous != 0) {
            guest::wr<float>(camera + kCamYaw, wrap_angle(guest::rd<float>(camera + kCamYaw) - previous));
            if (twin_angles(guest::rd<uint8_t>(camera + kCamPlayer)))
                guest::wr<float>(camera + kCamTwinYaw, wrap_angle(guest::rd<float>(camera + kCamTwinYaw) - previous));
        }
        return 0;
    }
    if (!vr_camera::follows_player() || !vr_camera::first_person_active() || menu_has_selection())
        return 0;
    const auto head = xr::head_view();
    if (!head.valid)
        return 0;
    const float* q = head.quat;
    const float fx = -2.f * (q[0] * q[2] + q[3] * q[1]), fz = 2.f * (q[0] * q[0] + q[1] * q[1]) - 1.f;
    const float horizontal = std::hypot(fx, fz);
    // Looking almost straight up/down must not flip the walking heading.
    if (!std::isfinite(horizontal) || horizontal < .2f)
        return 0;
    const float heading = std::atan2(-fx, -fz), delta = wrap(heading - g.applied.load());
    const float yaw = guest::rd<float>(camera + kCamYaw);
    if (!std::isfinite(yaw) || !std::isfinite(delta))
        return 0;
    guest::wr<float>(camera + kCamYaw, wrap_angle(yaw + delta));
    if (twin_angles(guest::rd<uint8_t>(camera + kCamPlayer)))
        guest::wr<float>(camera + kCamTwinYaw, wrap_angle(guest::rd<float>(camera + kCamTwinYaw) + delta));
    // Keep the third-person auto-recentre from steering a first-person walker.
    guest::wr<uint32_t>(camera + kCamIdle, 0);
    guest::wr<uint8_t>(camera + kCamManual, 1);
    g.applied.store(heading);
    return 0;
}
} // namespace
void install(const FeatureInstall& in) { in.hooks.add_mid(in.base + play_detail::kCamStick, &turn); }
void remove() { g.applied.store(0); }
float applied_yaw() { return g.applied.load(); }
bool follow_yaw(uint64_t base, float& radians) {
    const uint64_t manager = guest::deref(base + play_detail::kCameraManager);
    const uint64_t camera = manager + play_detail::kMgrFollow;
    if (!manager || !guest::ok(camera, play_detail::kCamYaw + 4))
        return false;
    const float native = guest::rd<float>(camera + play_detail::kCamYaw);
    if (!std::isfinite(native))
        return false;
    radians = native - 3.14159265359f - g.applied.load();
    return true;
}
} // namespace nxrt::games::pkp::vr_locomotion
