// SPDX-License-Identifier: GPL-3.0-or-later
// Articulated controller hand geometry and its shared fingertip transform.
#include "render/pkp_vr_hand_mesh.h"
#include "core/pkp_settings.h"
#include "core/pkp_vr_values.h"
#include "render/pkp_vr_glove_mesh.inc"
#include <algorithm>
#include <cmath>
namespace nxrt::games::pkp::vr_hand_mesh {
using namespace spatial;
namespace {
constexpr float kPi = 3.14159265359f;
struct Color {
    float r, g, b;
};
constexpr Color kDitto{.479f, .238f, .658f};
struct State {
    float curl[2][2] = {};
    uint64_t time = 0;
} state;
} // namespace
void animate(uint64_t now, const xr::HandView& left, const xr::HandView& right) {
    const float dt = state.time ? std::clamp(static_cast<float>(now - state.time) * 1e-9f, 0.f, .1f) : .1f;
    state.time = now;
    for (int h = 0; h < 2; ++h) {
        const auto& hand = h ? right : left;
        const float want[] = {hand.trigger, hand.squeeze};
        for (int j = 0; j < 2; ++j)
            state.curl[h][j] += (std::clamp(want[j], 0.f, 1.f) - state.curl[h][j]) * (1 - std::exp(-dt * 22.f));
    }
}
// [vr] hand_size: wrist to fingertip in metres. hand_roll: degrees the thumbs turn up from palm-down (a relaxed controller grip).
// hand_pitch: degrees the fingers tip down from the pointing ray.
float hand_size() {
    static const float v = vr_value("hand_size", 0.19, 0.08, 0.40);
    return v;
}
float hand_roll() {
    static const float v = vr_value("hand_roll", 45.0, -90.0, 90.0) * kPi / 180.f;
    return v;
}
float hand_pitch() {
    static const float v = vr_value("hand_pitch", -12.0, -60.0, 60.0) * kPi / 180.f;
    return v;
}

// Where a glove is: the aim pose orients it (fingers along the pointing ray), the grip pose places the palm on the handle.

Frame frame(const xr::HandView& h, int side) {
    Frame f;
    if (!h.grip.valid)
        return f;
    const xr::EyeView& orient = h.aim.valid ? h.aim : h.grip;
    f.valid = true;
    f.index_curl = state.curl[side][0];
    f.fingers_curl = state.curl[side][1];
    f.animated = settings::get_bool(settings::Key::VrExpressiveHands);
    f.side = side;
    f.size = hand_size();
    std::copy(std::begin(orient.quat), std::end(orient.quat), f.quat);
    const float roll = side ? -hand_roll() : hand_roll(), pitch = hand_pitch();
    f.roll_c = std::cos(roll), f.roll_s = std::sin(roll), f.pitch_c = std::cos(pitch), f.pitch_s = std::sin(pitch);
    f.origin = vec(h.grip.pos) + rotate(f.quat, V{0, .02f, .30f * f.size});
    return f;
}
// A hand-local direction (fingers +Y, palm +Z) in the aim pose's frame: X -> -X, +Y -> -Z (forward), +Z -> -Y (palm down), then the roll
// about the pointing ray and the pitch about the hand's side axis.
V direction(const Frame& f, V p) {
    V a{-p.x, -p.z, -p.y};
    a = {a.x * f.roll_c - a.y * f.roll_s, a.x * f.roll_s + a.y * f.roll_c, a.z};
    a = {a.x, a.y * f.pitch_c - a.z * f.pitch_s, a.y * f.pitch_s + a.z * f.pitch_c};
    return rotate(f.quat, a);
}
V point(const Frame& f, V p) { return f.origin + direction(f, p * f.size); }

// A cartoon glove. The index finger closes with the trigger, the other fingers with the grip, about the knuckle line. Lit from above.
// squash < 1 pulls the whole glove in toward the middle of the palm (the start of a Ditto morph).
void glove(xr::SpatialScene& scene, const Frame& f, const xr::HandView& h, float squash) {
    const vr_glove::Mesh& mesh = f.side ? vr_glove::kRight : vr_glove::kLeft;
    const bool animated = f.animated;
    const float index_close = (animated ? f.index_curl : std::clamp(h.trigger, 0.f, 1.f)) * 1.4f,
                close = (animated ? f.fingers_curl : std::clamp(h.squeeze, 0.f, 1.f)) * 1.4f;
    constexpr float kKnuckle = .47f;
    const V light = norm(V{-.4f, 1, .3f});
    auto& s = scene;
    if (s.count + mesh.index_count > xr::SpatialScene::kMaxVertices)
        return;
    V world[1024];
    Color shade[1024];
    const uint32_t n = std::min<uint32_t>(mesh.vertex_count, 1024);
    for (uint32_t i = 0; i < n; ++i) {
        const auto& v = mesh.vertices[i];
        V p{v.pos[0], v.pos[1], v.pos[2]}, nrm{v.normal[0], v.normal[1], v.normal[2]};
        const float bend = v.curl * (v.index ? index_close : close);
        if (animated && bend > 0 && p.y > .70f) {
            const float a = bend * .45f * std::clamp((p.y - .70f) / .20f, 0.f, 1.f), c = std::cos(a), sn = std::sin(a), y = p.y - .70f;
            p = {p.x, .70f + y * c - p.z * sn, y * sn + p.z * c};
            nrm = {nrm.x, nrm.y * c - nrm.z * sn, nrm.y * sn + nrm.z * c};
        }
        if (bend > 0) { // toward the palm (+Z) about the knuckle line
            const float c = std::cos(bend), sn = std::sin(bend), y = p.y - kKnuckle;
            p = {p.x, kKnuckle + y * c - p.z * sn, y * sn + p.z * c};
            nrm = {nrm.x, nrm.y * c - nrm.z * sn, nrm.y * sn + nrm.z * c};
        }
        if (squash < 1) {
            const V mid{0, .40f, .05f};
            p = mid + (p - mid) * squash;
        }
        world[i] = point(f, p);
        const float lit = v.shade * (.55f + .55f * std::max(0.f, dot(direction(f, nrm), light)));
        shade[i] = {kDitto.r * lit, kDitto.g * lit, kDitto.b * lit};
    }
    for (uint32_t t = 0; t + 2 < mesh.index_count; t += 3) {
        const uint16_t a = mesh.indices[t], b = mesh.indices[t + 1], c = mesh.indices[t + 2];
        if (a >= n || b >= n || c >= n)
            continue;
        for (uint16_t k : {a, b, c}) {
            auto& out = s.vertices[s.count++];
            out = {{world[k].x, world[k].y, world[k].z}, {shade[k].r, shade[k].g, shade[k].b, 1}, {0, 0}, 0};
        }
    }
}
// Keep the holding palm behind the case; the free hand retains its exact interactive fingertip pose.
// The right index fingertip, straight or pulled in by the trigger.
V index_tip(const Frame& f, float trigger) {
    const float* t = (f.side ? vr_glove::kRight : vr_glove::kLeft).index_tip;
    V p{t[0], t[1], t[2]};
    if (f.animated) {
        trigger = f.index_curl;
        const float bend = trigger * 1.4f * .45f * std::clamp((p.y - .70f) / .20f, 0.f, 1.f), c = std::cos(bend), sn = std::sin(bend),
                    y = p.y - .70f;
        p = {p.x, .70f + y * c - p.z * sn, y * sn + p.z * c};
    }
    const float a = std::clamp(trigger, 0.f, 1.f) * 1.4f, c = std::cos(a), sn = std::sin(a), y = p.y - .47f;
    return point(f, {p.x, .47f + y * c - p.z * sn, y * sn + p.z * c});
}

} // namespace nxrt::games::pkp::vr_hand_mesh
