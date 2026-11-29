// SPDX-License-Identifier: GPL-3.0-or-later
// Tracked physical camera: native Photo Mode owns pictures and storage.
#include "render/pkp_vr_photo.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "nxrt/log.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "nxrt/screenshot.h"
#include "nxrt/spatial_grab.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_camera.h"
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
namespace nxrt::games::pkp {
namespace {
using namespace spatial;
struct State {
    uint64_t base = 0, epoch = 0, since = 0, logged = 0;
    bool active = false, ready = false;
    int hand = 1;
    Grabbable camera;
    Vec3 anchor, axis[3];
    std::filesystem::path pending;
    uint64_t checked = 0;
} g;
Vec3 world(Vec3 p) { return g.anchor + g.axis[0] * p.x + g.axis[1] * p.y + g.axis[2] * p.z; }
RigidPose initial(const xr::HandView& hv, const xr::EyeView& head, int hand) {
    const Vec3 normal = norm(vec(head.center) - (vec(hv.grip.pos) + Vec3{0, .1f, 0}));
    Vec3 right = cross({0, 1, 0}, normal);
    if (length(right) < .1f)
        right = cross(rotate(head.quat, {0, 0, -1}), normal);
    right = norm(right);
    const Vec3 up = cross(normal, right);
    return {vec(hv.grip.pos) + right * (hand ? -.17f : .17f) + up * .07f, right, up, normal};
}
void frame(::Ctx*) {
    if (!g.pending.empty() && qpc::now_ns() - g.checked > 250000000ull) {
        g.checked = qpc::now_ns();
        std::error_code ec;
        if (std::filesystem::file_size(g.pending, ec) > 0 && !ec) {
            NXLOG_I("vr", "camera photo saved: %s", g.pending.string().c_str());
            notices::post("vr-photo", "Camera photo saved in vr-photos.", 3);
            g.pending.clear();
        }
    }
    if (!g.active)
        return;
    const auto head = xr::head_view();
    const auto hv = xr::hand_view(g.hand);
    if (!xr::running() || !head.valid || head.reference_epoch != g.epoch) {
        vr_photo::end();
        return;
    }
    const uint64_t manager = guest::deref(g.base + layout::kCameraManager);
    if (!g.ready && guest::ok(manager, layout::kActiveCameraIndex + 1) && guest::rd<int8_t>(manager + layout::kActiveCameraIndex) == 3) {
        g.ready = true;
        xr::set_spatial_panel(true);
    }
    if (hv.grip.valid) {
        if (qpc::now_ns() - g.since < 600000000ull)
            g.camera.hold(g.hand, vec(hv.grip.pos), hv.grip.quat, initial(hv, head, g.hand));
        g.camera.follow(vec(hv.grip.pos), hv.grip.quat);
    }
}
void install(const FeatureInstall& in) { g.base = in.base; }
void remove() {
    vr_photo::end();
    g = {};
}
} // namespace
bool vr_photo::begin(int hand) {
    const auto head = xr::head_view();
    const auto hv = xr::hand_view(hand);
    if (!head.valid || !hv.grip.valid)
        return false;
    float p[3] = {}, v[3];
    if (!vr_camera::reference_point(p, head.reference_epoch, v))
        return false;
    g.anchor = vec(v);
    for (int i = 0; i < 3; ++i) {
        p[0] = p[1] = p[2] = 0;
        p[i] = 1;
        if (!vr_camera::reference_point(p, head.reference_epoch, v))
            return false;
        g.axis[i] = vec(v) - g.anchor;
    }
    g.hand = hand;
    g.epoch = head.reference_epoch;
    g.since = qpc::now_ns();
    g.logged = 0;
    g.camera.hold(hand, vec(hv.grip.pos), hv.grip.quat, initial(hv, head, hand));
    g.active = true;
    g.ready = false;
    NXLOG_I("vr", "physical camera: drawn in hand %d", hand);
    return true;
}
void vr_photo::capture() {
    if (!active())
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
    if (screenshot::request(path.string().c_str(), true)) {
        g.pending = path;
        g.checked = qpc::now_ns();
    }
}
void vr_photo::end() {
    g.active = false;
    g.ready = false;
    g.camera.clear();
    xr::set_spatial_panel(false);
}
bool vr_photo::active() { return g.active && g.ready; }
int vr_photo::holding_hand() { return active() ? g.hand : -1; }
bool vr_photo::place(uint64_t view) {
    if (!g.active || !g.camera.valid() || !guest::ok(view, layout::kVrViewEye + 48))
        return false;
    const uint64_t manager = guest::deref(g.base + layout::kCameraManager);
    if (!guest::ok(manager, layout::kActiveCameraIndex + 1) || guest::rd<int8_t>(manager + layout::kActiveCameraIndex) != 3)
        return false;
    const auto& pose = g.camera.pose();
    const Vec3 eye = world(pose.origin - pose.normal * .12f), look = world(pose.origin - pose.normal * 1.12f);
    const Vec3 up = (g.axis[0] * pose.up.x + g.axis[1] * pose.up.y + g.axis[2] * pose.up.z) * (1.f / xr::world_scale());
    float out[12];
    if (!guest::read(view + layout::kVrViewEye, out, sizeof out))
        return false;
    out[0] = eye.x;
    out[1] = eye.y;
    out[2] = eye.z;
    out[4] = look.x;
    out[5] = look.y;
    out[6] = look.z;
    out[8] = up.x;
    out[9] = up.y;
    out[10] = up.z;
    std::memcpy(reinterpret_cast<void*>(view + layout::kVrViewEye), out, sizeof out);
    const auto now = qpc::now_ns();
    if (now - g.logged > 3000000000ull) {
        g.logged = now;
        NXLOG_I("vr", "physical camera: native lens eye %.1f %.1f %.1f, forward %.3f %.3f %.3f", eye.x, eye.y, eye.z, -pose.normal.x,
                -pose.normal.y, -pose.normal.z);
    }
    return true;
}
void vr_photo::draw(xr::SpatialScene& scene) {
    if (!active() || !g.camera.valid())
        return;
    const auto& p = g.camera.pose();
    MeshWriter mesh(scene);
    auto at = [&](float x, float y, float z) { return p.origin + p.right * x + p.up * y + p.normal * z; };
    mesh.rounded_box(p.origin, p.right, p.up, .43f, .25f, .045f, .018f, {.025f, .035f, .045f});
    const float side = g.hand ? .185f : -.185f;
    mesh.rounded_box(at(side, 0, 0), p.right, p.up, .09f, .28f, .075f, .035f, {.70f, .018f, .025f});
    mesh.rounded_box(at(side, .09f, .040f), p.right, p.up, .085f, .008f, .002f, .003f, {.9f, .66f, .08f});
    mesh.rounded_box(at(side, .145f, 0), p.right, p.up, .04f, .014f, .035f, .006f, {.03f, .035f, .04f});
    const Vec3 screen = at(-side * .12f, 0, .025f);
    mesh.rounded_box(screen, p.right, p.up, .325f, .197f, .006f, .012f, {.1f, .25f, .28f});
    mesh.quad(screen + p.normal * .004f, p.right, p.up, .31f, .174375f, {1, 1, 1}, 1);
    scene.picture_rect[0] = scene.picture_rect[1] = 0;
    scene.picture_rect[2] = scene.picture_rect[3] = 1;
    // The forward barrel is on the opposite side of the rear live display.
    auto barrel = [&](float z, float radius, float depth, Vec3 color) {
        constexpr int n = 24;
        const Vec3 center = at(0, 0, z);
        for (int i = 0; i < n; ++i) {
            const float a = i * 6.2831853f / n, b = (i + 1) * 6.2831853f / n;
            const Vec3 u = (p.right * std::cos(a) + p.up * std::sin(a)) * radius, v = (p.right * std::cos(b) + p.up * std::sin(b)) * radius;
            const Vec3 back = p.normal * (depth * .5f), front = back * (-1);
            mesh.triangle(center + front, center + u + front, center + v + front, color * .65f);
            mesh.triangle(center + u + back, center + u + front, center + v + front, color);
            mesh.triangle(center + u + back, center + v + front, center + v + back, color * .8f);
        }
    };
    barrel(-.055f, .078f, .07f, {.68f, .015f, .025f});
    barrel(-.10f, .083f, .022f, {.025f, .035f, .04f});
    barrel(-.114f, .066f, .006f, {.06f, .20f, .25f});
    mesh.rounded_box(at(0, .112f, -.024f), p.right, p.up, .28f, .005f, .001f, .002f, {.2f, .8f, .85f});
}
const Feature kVrPhotoFeature = {.name = "vr_photo", .install = &install, .remove = &remove, .game_frame = &frame};
} // namespace nxrt::games::pkp
