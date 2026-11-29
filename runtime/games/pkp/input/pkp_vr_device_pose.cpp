// SPDX-License-Identifier: GPL-3.0-or-later
// Controller-relative calibration data is separate from gameplay saves.
#include "input/pkp_vr_device_pose.h"
#include "core/pkp_settings.h"
#include "nxrt/file_write.h"
#include "nxrt/notices.h"
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
namespace nxrt::games::pkp::vr_device_pose {
namespace {
using namespace spatial;
struct Entry {
    bool valid = false;
    RigidPose pose;
};
struct State {
    bool loaded = false, staged = false, wait_release = false;
    int pending = -1;
    std::array<Entry, 6> entries;
} g;
constexpr const char* file = "vr-device-poses.txt";
int index(Device d, int h) { return static_cast<int>(d) * 2 + h; }
bool valid(const RigidPose& p) {
    const Vec3 axes[] = {p.origin, p.right, p.up, p.normal};
    for (auto v : axes)
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
            return false;
    return length(p.origin) < .9f && std::fabs(length(p.right) - 1) < .02f && std::fabs(length(p.up) - 1) < .02f &&
           std::fabs(length(p.normal) - 1) < .02f && std::fabs(dot(p.right, p.up)) < .02f && dot(cross(p.right, p.up), p.normal) > .98f;
}
void load() {
    if (g.loaded)
        return;
    g.loaded = true;
    std::ifstream in(file);
    std::string version;
    std::getline(in, version);
    if (version != "POKOPIA-VR-GRIPS-1")
        return;
    int i;
    RigidPose p;
    while (in >> i >> p.origin.x >> p.origin.y >> p.origin.z >> p.right.x >> p.right.y >> p.right.z >> p.up.x >> p.up.y >> p.up.z >>
           p.normal.x >> p.normal.y >> p.normal.z)
        if (i >= 0 && i < 6 && valid(p))
            g.entries[i] = {true, p};
}
bool save() {
    std::ostringstream out;
    out.precision(9);
    out << "POKOPIA-VR-GRIPS-1\n";
    for (int i = 0; i < 6; ++i)
        if (g.entries[i].valid) {
            const auto& p = g.entries[i].pose;
            out << i;
            for (auto v : {p.origin, p.right, p.up, p.normal})
                out << ' ' << v.x << ' ' << v.y << ' ' << v.z;
            out << '\n';
        }
    std::string error;
    if (write_file_atomic(file, out.str(), &error))
        return true;
    notices::post("vr-grip", "Could not save hold calibration; try again.", 4);
    return false;
}
} // namespace
bool available(Device d, int h) {
    load();
    return h >= 0 && h < 2 && settings::get_bool(settings::Key::VrCustomGrips) && g.entries[index(d, h)].valid;
}
RigidPose initial(Device d, int h, Vec3 grip, const float q[4], const RigidPose& fallback) {
    if (!available(d, h))
        return fallback;
    const auto& p = g.entries[index(d, h)].pose;
    return {grip + rotate(q, p.origin), rotate(q, p.right), rotate(q, p.up), rotate(q, p.normal)};
}
void arm(Device d) {
    load();
    g.pending = static_cast<int>(d);
    g.staged = false;
    notices::post("vr-grip", "Draw the device. Leave it floating at the angle you want, then grip its case comfortably to save that hold.",
                  9);
}
void cancel() {
    g.pending = -1;
    g.staged = false;
}
void prepare(Device d, Grabbable& object) {
    if (g.pending == static_cast<int>(d) && !g.staged && object.valid()) {
        object.release();
        g.staged = true;
        g.wait_release = true;
    }
}
bool can_grab(Device d) {
    if (g.pending != static_cast<int>(d) || !g.staged)
        return true;
    if (g.wait_release && xr::hand_view(0).squeeze < .35f && xr::hand_view(1).squeeze < .35f)
        g.wait_release = false;
    return !g.wait_release;
}
void grabbed(Device d, int h, const Grabbable& object) {
    if (g.pending != static_cast<int>(d) || !g.staged || g.wait_release || h < 0 || h > 1 || !object.valid())
        return;
    const auto hand = xr::hand_view(h);
    if (!hand.grip.valid)
        return;
    const float q[] = {-hand.grip.quat[0], -hand.grip.quat[1], -hand.grip.quat[2], hand.grip.quat[3]};
    const auto& p = object.pose();
    RigidPose r{rotate(q, p.origin - vec(hand.grip.pos)), rotate(q, p.right), rotate(q, p.up), rotate(q, p.normal)};
    if (!valid(r))
        return;
    const int i = index(d, h);
    const auto before = g.entries[i];
    g.entries[i] = {true, r};
    if (!save()) {
        g.entries[i] = before;
        return;
    }
    settings::set_bool(settings::Key::VrCustomGrips, true);
    cancel();
    xr::haptic(h, .22f, .04f);
    notices::post("vr-grip", "Hold saved for this device and hand.", 4);
}
bool reset(Device d) {
    load();
    const auto before = g.entries;
    g.entries[index(d, 0)] = {};
    g.entries[index(d, 1)] = {};
    if (!save()) {
        g.entries = before;
        return false;
    }
    cancel();
    return true;
}
} // namespace nxrt::games::pkp::vr_device_pose
