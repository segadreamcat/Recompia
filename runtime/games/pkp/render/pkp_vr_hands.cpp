// SPDX-License-Identifier: GPL-3.0-or-later
// First-person view models and wrist interaction. Native character animation
// and gameplay remain authoritative.
#include "render/pkp_vr_hands.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "core/pkp_settings.h"
#include "core/pkp_vr_values.h"
#include "input/pkp_aim.h"
#include "input/pkp_play.h"
#include "input/pkp_vr_breath.h"
#include "input/pkp_vr_feeding.h"
#include "input/pkp_vr_headbutt.h"
#include "input/pkp_vr_inventory.h"
#include "input/pkp_vr_placement.h"
#include "input/pkp_vr_recenter.h"
#include "input/pkp_vr_rototiller.h"
#include "input/pkp_vr_watering.h"
#include "nxrt/config.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "nxrt/rect_region.h"
#include "nxrt/spatial_math.h"
#include "nxrt/ui_layer.h"
#include "nxrt/xr.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_backpack.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_feedback.h"
#include "render/pkp_vr_glove_mesh.inc"
#include "render/pkp_vr_hand_mesh.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_petting.h"
#include "render/pkp_vr_photo.h"
#include "render/pkp_vr_rototiller.h"
#include "render/pkp_vr_tool_mesh.h"
#include "ui/pkp_menu.h"
#include "ui/pkp_vr_dialogue.h"
#include "ui/pkp_vr_menu.h"
#include "ui/pkp_vr_status.h"
#include "ui/pkp_vr_widgets.h"
#include "ui/pkp_vr_world_labels.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
namespace nxrt::games::pkp {
namespace {
constexpr float kPi = 3.14159265359f;
using namespace nxrt::spatial;
using V = Vec3;
struct Color {
    float r, g, b;
};
constexpr Color green{.14f, .65f, .19f};
// The character's selected move: a skill id (the move wheel's ids) at +0x1a of its move state at character + 0x3950 (0x2fa9a4 reads it,
// the wheel's next / previous at 0x2f9030 change it). Cut is skill 5 (its action is 883).
constexpr uint64_t kSelectedSkill = 0x3950 + 0x1a;
constexpr uint8_t kCutSkill = 5, kLeafageSkill = 1, kSmashSkill = 4;   // Leafage is skill 1 (its action is 878)
constexpr int kVineN = 65;   // shared rings along a smooth Leafage curve
struct State {
    uint64_t base = 0, time = 0, epoch = 0, pulse_until = 0, pulse = 0, cooldown = 0, cast_start = 0, vine_start = 0;
    std::atomic<bool> playing{false};
    bool touching = false, swiped = false, whip_armed = false;
    uint64_t grip_start = 0;
    bool grip_was = false, grip_cast = false;
    float swipe_x = 0, pull = 0;
    V previous, vine_origin, vine_direction;
    int pulse_hand = -1;
    uint16_t action = 0;
    uint8_t skill = 0;
    // The floating HUD: where it stands (local space) and which way it faces; it follows the head lazily
    bool ui_placed = false;
    V ui_center, ui_target;
    float ui_yaw = 0, ui_target_yaw = 0;
    float morph[2] = {};        // per hand: 0 the glove, 1 the Cut blade; animated between, Ditto style
    bool tool_on[2] = {}, tool_grip[2] = {};
    // Filter only the free end; all rings come from one smooth curve, never independent rigid links.
    V vine_tip[2];
    bool vine_live[2] = {};
    uint64_t lash_ns[2] = {};   // a whip just used Leafage: the vine lashes out along the swing
    V lash_dir[2];
    float lash_target[2][3] = {};
    bool lash_target_valid[2] = {};
    V swing_prev[2];
    uint64_t swing_time[2] = {}, cut_cooldown = 0;
    vr_rototiller::Gesture tiller;
    uint64_t tiller_next = 0;
    bool tilling = false, punch_ready[2] = {true,true};
    V punch_contact[2], punch_direction[2];
    xr::SpatialScene scene;
} g;
bool hand_captured(int hand) {
    return vr_inventory::captured(hand) || vr_handset::captured(hand) || vr_feeding::captured(hand) || vr_placement::captured(hand) ||
           vr_dialogue::active();
}
void triangle(V a, V b, V c, Color color, float picture = 0, V ua = {}, V ub = {}, V uc = {}) {
    auto &s = g.scene;
    if (s.count + 3 > xr::SpatialScene::kMaxVertices)
        return;
    const V p[] = {a, b, c}, uv[] = {ua, ub, uc};
    for (int i = 0; i < 3; ++i) {
        auto &v = s.vertices[s.count++];
        v = {{p[i].x, p[i].y, p[i].z}, {color.r, color.g, color.b, 1}, {uv[i].x, uv[i].y}, picture};
    }
}
void tube(V a, V b, float ra, float rb, Color color, bool cap = true) {
    const V dir = norm(b - a), u = norm(cross(dir, std::fabs(dir.y) < .9f ? V{0, 1, 0} : V{1, 0, 0})), v = cross(dir, u);
    for (int i = 0; i < 10; ++i) {
        float t0 = 2 * kPi * i / 10, t1 = 2 * kPi * (i + 1) / 10;
        V n0 = u * std::cos(t0) + v * std::sin(t0), n1 = u * std::cos(t1) + v * std::sin(t1);
        const float light = .72f + .28f * std::max(0.f, dot(n0, norm(V{-.4f, 1, .3f})));
        Color shade{color.r * light, color.g * light, color.b * light};
        triangle(a + n0 * ra, b + n0 * rb, b + n1 * rb, shade);
        triangle(a + n0 * ra, b + n1 * rb, a + n1 * ra, shade);
        if(cap) triangle(b, b + n1 * rb, b + n0 * rb, shade);
    }
}
void ball(const xr::EyeView &pose, V center, V radius, Color color) {
    auto point = [&](int ring, int side) {
        float p = kPi * ring / 6, t = 2 * kPi * side / 10;
        return vec(pose.pos) + rotate(pose.quat, center + V{radius.x * std::sin(p) * std::cos(t), radius.y * std::cos(p),
                                                            radius.z * std::sin(p) * std::sin(t)});
    };
    for (int y = 0; y < 6; ++y)
        for (int x = 0; x < 10; ++x) {
            Color c = color;
            float f = .75f + .25f * (1.f - y / 6.f);
            c.r *= f;
            c.g *= f;
            c.b *= f;
            triangle(point(y, x), point(y + 1, x), point(y + 1, x + 1), c);
            triangle(point(y, x), point(y + 1, x + 1), point(y, x + 1), c);
        }
}
// The character's purple, as the game draws it (sRGB 184, 134, 212), in the linear space the eye images are written in.
constexpr Color kDitto{.479f, .238f, .658f};

using HandFrame = vr_hand_mesh::Frame;
HandFrame hand_frame(const xr::HandView& hand, int side) { return vr_hand_mesh::frame(hand, side); }
V hand_dir(const HandFrame& frame, V point) { return vr_hand_mesh::direction(frame, point); }
V hand_point(const HandFrame& frame, V point) { return vr_hand_mesh::point(frame, point); }
using vr_hand_mesh::index_tip;
void glove(const HandFrame& frame, const xr::HandView& hand, float squash = 1) { vr_hand_mesh::glove(g.scene, frame, hand, squash); }
void held_glove(HandFrame f,xr::HandView hv) {
    const int phone=vr_handset::holding_hand();const auto bag=vr_inventory::panel();
    const bool holding=phone==f.side || (bag.active&&bag.hand==f.side) || vr_photo::holding_hand()==f.side;
    if(holding){hv.squeeze=.65f;hv.trigger=.15f;}
    if(phone==f.side){float offset[3];vr_handset::holding_offset(offset);f.origin=f.origin+vec(offset);}
    if (vr_menu::active()) {
        // Leave geometry room for readable settings; retain the exact index tip.
        const V tip = index_tip(f, hv.trigger);
        tube(hand_point(f, {-.16f, .12f, 0}), hand_point(f, {-.16f, .48f, 0}), .018f, .024f, kDitto);
        tube(hand_point(f, {0, .47f, 0}), tip, .008f, .006f, kDitto);
        tube(hand_point(f, {.20f, .24f, 0}), hand_point(f, {.30f, .43f, .1f}), .012f, .008f, kDitto);
    } else
        glove(f, hv);
}
// Wrist gear on the back of each glove's wrist. Left: a round smartwatch with a Poke Ball bezel (red top half, white bottom half, a black
// seam) and the native move wheel on its face. Right: a plain band carrying the native "Nearby Habitats" box. Face axes: right along the
// forearm (toward the fingers on the left wrist, toward the elbow on the right, so both read with the arm across the body), up across
// the wrist, normal out of the back of the hand.
struct Watch {
    V center, right, up, normal;
    float radius = .017f;   // face radius; the bezel ring goes out to radius * kBezel
};
constexpr float kBezel = 1.25f;
// [vr] watch_size: the watch's outer diameter, bezel included, in metres.
float watch_size() { static const float v = vr_value("watch_size", 0.056, 0.020, 0.100); return v; }
// Wrist cross-section of each glove, hand-local units: centre and half-widths across (X) and through (Z) the wrist.
constexpr float kWristY = .05f, kWristRx = .25f, kWristRz = .20f;
constexpr float kWristCx[2] = {-.044f, .046f}, kWristCz[2] = {-.004f, -.0065f};
// Native HUD rects (x, y, w, h of the 16:9 HUD in the square picture, before the VR HUD inset): the move wheel and the Nearby Habitats box.
constexpr float kWheelRect[] = {.80f, .65f, .19f, .16f};
Watch watch_pose(const HandFrame &f, int side) {
    Watch w;
    w.radius = watch_size() * .5f / kBezel;
    const float lift = .010f / f.size;   // the case sits on the band, just off the back of the wrist
    w.center = hand_point(f, {kWristCx[side], kWristY, kWristCz[side] - kWristRz - lift});
    const float flip = side ? -1.f : 1.f;
    w.right = norm(hand_dir(f, {0, flip, 0}));
    w.up = norm(hand_dir(f, {flip, 0, 0}));
    w.normal = norm(hand_dir(f, {0, 0, -1}));
    return w;
}
void band(const HandFrame &f, int side, float width, float grow = 1.08f) {
    const Color band{.05f, .05f, .07f};
    constexpr int kBand = 24;
    const float half = width * .5f / f.size;
    for (int i = 0; i < kBand; ++i) {
        const float a = 2 * kPi * i / kBand, b = 2 * kPi * (i + 1) / kBand;
        auto at = [&](float t, float dy) {
            return hand_point(f, {kWristCx[side] + kWristRx * grow * std::cos(t), kWristY + dy, kWristCz[side] + kWristRz * grow * std::sin(t)});
        };
        const float light = .7f + .3f * std::max(0.f, -std::sin(a));
        const Color col{band.r * light, band.g * light, band.b * light};
        triangle(at(a, -half), at(b, -half), at(b, half), col);
        triangle(at(a, -half), at(b, half), at(a, half), col);
    }
}
void watch(const HandFrame &f, const Watch &w, bool touched) {
    const Color red{.80f, .03f, .03f}, white{.92f, .92f, .92f}, black{.02f, .02f, .02f}, side_col{.06f, .06f, .07f}, face{1, 1, 1};
    band(f, 0, .018f);
    const float outer = w.radius * kBezel, seam = w.radius * .05f;
    tube(w.center - w.normal * .006f, w.center, outer, outer, side_col, false);
    constexpr int kRing = 48;
    const V z = w.normal * .0005f;
    for (int i = 0; i < kRing; ++i) {
        const float a = 2 * kPi * i / kRing, b = 2 * kPi * (i + 1) / kRing;
        const V p = w.right * std::cos(a) + w.up * std::sin(a), q = w.right * std::cos(b) + w.up * std::sin(b);
        const Color ring = std::sin(a + kPi / kRing) >= 0 ? red : white;   // top half red, bottom half white
        triangle(w.center + p * outer, w.center + q * outer, w.center + q * w.radius, ring);
        triangle(w.center + p * outer, w.center + q * w.radius, w.center + p * w.radius, ring);
        triangle(w.center + z, w.center + p * w.radius + z, w.center + q * w.radius + z, face, 1, {.5f, .5f, 0},
                 {.5f + .5f * std::cos(a), .5f - .5f * std::sin(a), 0}, {.5f + .5f * std::cos(b), .5f - .5f * std::sin(b), 0});
    }
    // the black seam across the bezel, on both sides of the face
    for (const float s : {1.f, -1.f}) {
        const V in = w.center + w.right * (s * w.radius) + z * .5f, out = w.center + w.right * (s * outer) + z * .5f;
        triangle(in - w.up * seam, out - w.up * seam, out + w.up * seam, black);
        triangle(in - w.up * seam, out + w.up * seam, in + w.up * seam, black);
    }
    vr_status::draw(g.scene, {w.center, w.right, w.up, w.normal}, outer);
    if (touched)   // a small light at the edge while a finger is on the face
        ball(xr::EyeView{}, w.center + w.up * (w.radius * .8f) + w.normal * .002f, {.003f, .003f, .003f}, green);
}
// Cut: each glove becomes a pale, curved scythe blade (the move borrows Scyther's), from the back of the wrist past the fingertips.
// grow 0..1 draws it part way out of the hand, still Ditto purple at the start (the end of a Ditto morph).
Color mix(Color a, Color b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
void boxing_glove(const HandFrame &f, int hand, float grow) {
    const auto mesh=vr_tool_mesh::boxing();
    for(size_t i=0;i+2<mesh.size();i+=3) {
        V p[3];
        for(int j=0;j<3;++j) {
            V v=vec(mesh[i+j].point);if(hand) v.x=-v.x;
            p[j]=hand_point(f,v*grow);
        }
        const auto &c=mesh[i].color;
        triangle(p[0],p[1],p[2],{c[0],c[1],c[2]});
    }
}
void blade(const HandFrame &f, float grow = 1) {
    // Scyther's scythe: a broad, flat sickle rising from the back of the wrist over the fingers and hooking down toward the palm side;
    // a pale silver face, a green ridge along its outer edge and a green cuff where it leaves the arm.
    const Color face = mix(kDitto, {.90f, .92f, .95f}, grow), shade = mix(kDitto, {.70f, .74f, .80f}, grow),
                ridge = mix(kDitto, {.42f, .72f, .30f}, grow), cuff = mix(kDitto, {.36f, .62f, .26f}, grow);
    static const float size = vr_value("blade_size", 1.7, 0.5, 3.0);
    const float k = size * std::max(grow, .05f);
    const float flip = f.side ? 1.f : -1.f;
    constexpr int kSeg = 16;
    // the sickle's two edges as curves from the wrist to the tip (hand units, y along the fingers, z toward the palm): the outer back
    // edge arcs high over the fingers, the inner cutting edge less, and they meet at the point, which hooks down past the fingertips
    auto curve = [&](V b, V m, V e, float t) { return (b * ((1 - t) * (1 - t)) + m * (2 * t * (1 - t)) + e * (t * t)) * k; };
    const V tip{flip * .05f, .62f, .62f};
    auto outer = [&](float t) { return curve({0, 0, -.14f}, {flip * .03f, 1.55f, -.02f}, tip, t); };
    auto inner = [&](float t) { return curve({0, .22f, -.02f}, {flip * .04f, 1.0f, .16f}, tip, t); };
    V po{}, pi{}, pr{};
    for (int seg = 0; seg <= kSeg; ++seg) {
        const float t = static_cast<float>(seg) / kSeg;
        const V o = outer(t), in = inner(t);
        const V d = o - in;   // the green ridge just outside the outer edge, narrowing to nothing at the point
        const float dl = std::sqrt(dot(d, d));
        const V rim = dl > 1e-4f ? o + d * (.045f * k * std::min(1.f, dl / (.12f * k)) / dl) : o;
        const V a = hand_point(f, o), b = hand_point(f, in), r = hand_point(f, rim);
        if (seg) {
            const Color col = seg % 2 ? face : mix(face, shade, .35f);   // faint bands, like the blade's sheen
            triangle(po, a, b, col), triangle(po, b, pi, col);
            triangle(pr, r, a, ridge), triangle(pr, a, po, ridge);
        }
        po = a, pi = b, pr = r;
    }
    tube(hand_point(f, {0, -.04f, -.10f}), hand_point(f, V{0, .12f, -.14f} * std::max(k, .3f)), .07f * f.size, .06f * f.size, cuff, true);
}
// The game's 2D layer (conversations, menus, prompts, talk bubbles) floats in the world on a large sheet in front of the player instead
// of being painted on the eyes: only the pixels the 2D layer drew are shown (picture 2), the sheet stays where it is while the head looks
// around and glides back in front once the head has turned well away. The move wheel, already on the watch, is left out of it.
// [vr] ui_distance and ui_width in metres, ui_follow the head turn (degrees) that brings it back in front.
void hud_sheet(const xr::EyeView &head, uint64_t now, const float *hud, const float *hole) {
    if(vr_photo::active()) { vr_photo::draw(g.scene); return; }
    if(vr_handset::active()) { vr_handset::draw(g.scene); return; }
    const auto panel=vr_inventory::panel();
    if(panel.active) { vr_backpack::draw(g.scene,panel); return; }
    if(vr_inventory::hide_models()) return;
    if (vr_dialogue::draw(g.scene, hud))
        return;
    static uint64_t last = now;
    const float dt = std::min(static_cast<float>(now - last) * 1e-9f, .1f);
    last = now;
    const float dist = vr_value("ui_distance", 1.5, 0.6, 4.0), width = vr_value("ui_width", 1.7, 0.5, 5.0);
    const float follow = vr_value("ui_follow", 40, 10, 120) * kPi / 180;
    V fwd = rotate(head.quat, {0, 0, -1});
    fwd.y = 0;
    if (fwd.x * fwd.x + fwd.z * fwd.z < 1e-4f) fwd = {0, 0, -1};
    fwd = norm(fwd);
    const float yaw = std::atan2(fwd.x, -fwd.z);
    const V eye = vec(head.center);
    const V want = eye + fwd * dist + V{0, vr_value("ui_height", 0.0, -1.0, 1.0), 0};   // level with the eyes
    float turn = yaw - g.ui_yaw;
    while (turn > kPi) turn -= 2 * kPi;
    while (turn < -kPi) turn += 2 * kPi;
    const V off = g.ui_center - eye;
    const float away = std::sqrt(off.x * off.x + off.z * off.z);
    if (!g.ui_placed) {
        g.ui_placed = true;
        g.ui_center = g.ui_target = want;
        g.ui_yaw = g.ui_target_yaw = yaw;
    } else if (std::fabs(turn) > follow || std::fabs(away - dist) > .6f) {
        g.ui_target = want;
        g.ui_target_yaw = yaw;
    }
    // glide toward the target (about a third of a second)
    const float a = std::min(1.f, dt * 6);
    g.ui_center = g.ui_center + (g.ui_target - g.ui_center) * a;
    float dy = g.ui_target_yaw - g.ui_yaw;
    while (dy > kPi) dy -= 2 * kPi;
    while (dy < -kPi) dy += 2 * kPi;
    g.ui_yaw += dy * a;
    const V right{std::cos(g.ui_yaw), 0, std::sin(g.ui_yaw)}, up{0, 1, 0};
    const float hw = width * .5f, hh = hw * hud[3] / hud[2] * 1.f;   // the band's own shape (16:9 at full HUD)
    const auto labels = vr_world_labels::snapshot();
    // Extend the source only as far as active labels need. Keeping the crop
    // tight preserves HUD texel density without allocating larger picture images.
    if (labels.count) {
        auto* r = g.scene.picture_rect + 4;
        float x0 = r[0], y0 = r[1], x1 = r[0] + r[2], y1 = r[1] + r[3];
        for (uint32_t i = 0; i < labels.count; ++i) {
            const auto& p = labels.rects[i];
            x0 = std::min(x0, p[0]);
            y0 = std::min(y0, p[1]);
            x1 = std::max(x1, p[0] + p[2]);
            y1 = std::max(y1, p[1] + p[3]);
        }
        r[0] = x0;
        r[1] = y0;
        r[2] = x1 - x0;
        r[3] = y1 - y0;
    }
    const float* source = g.scene.picture_rect + 4;
    // the sheet in band coordinates (u right, v down), cut around the hole the watch's wheel leaves
    auto rect = [&](float u0, float v0, float u1, float v1) {
        if (u1 <= u0 || v1 <= v0) return;
        auto at = [&](float u, float v) { return g.ui_center + right * ((u - .5f) * 2 * hw) + up * ((.5f - v) * 2 * hh); };
        const Color white{1, 1, 1};
        auto uv = [&](float u, float v) {
            return V{(hud[0] + u * hud[2] - source[0]) / source[2], (hud[1] + v * hud[3] - source[1]) / source[3], 0};
        };
        triangle(at(u0, v0), at(u0, v1), at(u1, v1), white, 2, uv(u0, v0), uv(u0, v1), uv(u1, v1));
        triangle(at(u0, v0), at(u1, v1), at(u1, v0), white, 2, uv(u0, v0), uv(u1, v1), uv(u1, v0));
    };
    RectPieces<> pieces({0, 0, 1, 1});
    auto subtract = [&](const float* p, float pad) {
        pieces.subtract({(p[0] - pad - hud[0]) / hud[2], (p[1] - pad - hud[1]) / hud[3], (p[0] + p[2] + pad - hud[0]) / hud[2],
                         (p[1] + p[3] + pad - hud[1]) / hud[3]});
    };
    if (hole && hole[2] > 0)
        subtract(hole, .012f * hud[2]);
    for (uint32_t i = 0; i < labels.count; ++i)
        subtract(labels.rects[i].data(), 0);
    for (size_t i = 0; i < pieces.count; ++i) {
        const auto& p = pieces.values[i];
        rect(p.x0, p.y0, p.x1, p.y1);
    }
    vr_world_labels::draw(g.scene, head, labels);
}
// The game's whole 2D layer: all of the square picture (its 2D reaches above and below the 16:9 middle, the conversation box among it),
// moved by the user's HUD inset. Lifting all of it leaves no edge of the painted-back world inside the view.
void hud_band(float out[4]) {
    const float scale = static_cast<float>(settings::get_double(settings::Key::VrHudScale));
    out[0] = out[1] = .5f - .5f * scale, out[2] = out[3] = scale;
}
// Leafage uses a continuous cubic curve with shared mesh rings. The tip follows with a short,
// time-based lag, while the root stays attached to the hand. No independently swinging links.
void vine(const HandFrame &f, int h, float grow, uint64_t now) {
    static const float reach = vr_value("vine_length", .85, 0.3, 3.0);
    static uint64_t last[2] = {};
    const float dt = last[h] ? std::clamp(static_cast<float>(now - last[h]) * 1e-9f, 0.f, .05f) : .011f;
    last[h] = now;
    const V root = hand_point(f, {0, .55f, 0}), out = norm(hand_dir(f, {0, 1, 0}));
    const float phase = g.lash_ns[h] ? static_cast<float>(now - g.lash_ns[h]) * 1e-9f / .5f : 1.f;
    const float lash = phase < 1 ? std::sin(kPi * phase) : 0.f;
    const float extent = reach * std::max(grow, .05f);
    const V direction = norm(out * (1 - lash) + g.lash_dir[h] * lash);
    V desired = root + direction * (extent * (1 + .25f * lash));
    float target[3];
    const bool targeted = lash > 0 && g.lash_target_valid[h] && vr_camera::world_point(g.lash_target[h], g.epoch, target);
    if (targeted) desired = desired * (1 - lash) + vec(target) * lash;
    if (!g.vine_live[h]) g.vine_tip[h] = desired;
    else g.vine_tip[h] = g.vine_tip[h] + (desired - g.vine_tip[h]) * (1 - std::exp(-24.f * dt));
    g.vine_live[h] = true;
    // Bound the lag after a tracking jump; a vine cannot stretch across the room.
    V delta = g.vine_tip[h] - root;
    if (!targeted && length(delta) > extent * 1.3f) g.vine_tip[h] = root + norm(delta) * (extent * 1.3f);
    const V tip = g.vine_tip[h];
    const V c1 = root + out * (extent * .34f);
    const V c2 = tip - direction * (extent * .27f) + V{0, -extent * .12f * (1 - lash), 0};
    V rings[kVineN][8];
    const V chord = norm(tip - root);
    const V hand_side = hand_dir(f, {1, 0, 0});
    V side = hand_side - chord * dot(hand_side, chord);
    if (length(side) < .1f) side = cross(chord, V{0, 0, 1});
    side = norm(side);
    const V wave_side = side;
    const float wave_time = static_cast<float>(std::fmod(now * 1e-9, 2 * kPi / 1.8));
    const float amplitude = .055f * grow * (1 - .90f * lash);
    for (int i = 0; i < kVineN; ++i) {
        const float u = static_cast<float>(i) / (kVineN - 1), v = 1 - u;
        const float end_fade = std::sin(kPi * u);
        const float envelope = end_fade * end_fade, denv = 2 * kPi * end_fade * std::cos(kPi * u);
        const float phase = 4 * kPi * u - 1.8f * wave_time + h * 1.4f;
        const V wave = wave_side * (std::sin(phase) * amplitude * envelope);
        const V dwave = wave_side * ((denv * std::sin(phase) + envelope * 4 * kPi * std::cos(phase)) * amplitude);
        const V center = root * (v*v*v) + c1 * (3*v*v*u) + c2 * (3*v*u*u) + tip * (u*u*u) + wave;
        const V tangent = norm((c1-root) * (3*v*v) + (c2-c1) * (6*v*u) + (tip-c2) * (3*u*u) + dwave);
        // Transport the cross section along the bend instead of restarting each cylinder's frame.
        side = norm(side - tangent * dot(side, tangent));
        const V up = cross(tangent, side);
        const float radius = .016f * (1 - u * .7f);
        for (int j = 0; j < 8; ++j) {
            const float angle = 2 * kPi * j / 8;
            rings[i][j] = center + (side * std::cos(angle) + up * std::sin(angle)) * radius;
        }
    }
    for (int i = 1; i < kVineN; ++i) {
        const float u = static_cast<float>(i) / (kVineN - 1);
        const Color col = mix(kDitto, {.30f, .78f, .25f}, std::min(1.f, u * 1.6f));
        for (int j = 0; j < 8; ++j) {
            const int next = (j + 1) % 8;
            triangle(rings[i-1][j], rings[i][j], rings[i][next], col);
            triangle(rings[i-1][j], rings[i][next], rings[i-1][next], col);
            if (i == kVineN - 1) triangle(tip, rings[i][next], rings[i][j], col);
        }
    }
}
void pulse(uint64_t buttons, uint64_t now, int hand = 1) {
    g.pulse = buttons;
    g.pulse_hand = hand;
    g.pulse_until = now + 120000000ull;
}
void reset_interaction() {
    g.tiller.reset(); g.tilling = false; g.tiller_next = 0;
    g.punch_ready[0] = g.punch_ready[1] = true;
    g.touching = g.swiped = g.whip_armed = false;
    g.time = g.pulse_until = g.grip_start = 0;
    g.grip_was = g.grip_cast = false;
    g.pulse_hand=-1;
    for(int h=0;h<2;++h) {
        g.morph[h]=0;g.vine_live[h]=false;g.swing_time[h]=g.lash_ns[h]=0;
        if (!xr::running() || !settings::get_bool(settings::Key::VrFirstPerson)) g.tool_on[h]=false;
        g.tool_grip[h]=xr::hand_view(h).squeeze>.5f;
    }
    uint64_t buttons=0,capture=0;
    vr_inventory::merge_input(buttons,capture);
    vr_photo::merge_input(buttons,capture);
    vr_handset::merge_input(buttons,capture);
    vr_feeding::merge_input(buttons, capture);
    vr_placement::merge_input(buttons, capture);
    vr_watering::merge_input(buttons, capture);
    vr_dialogue::merge_input(buttons, capture);
    buttons |= vr_breath::buttons() | vr_headbutt::buttons();
    xr::spatial_input(buttons,capture,qpc::now_ns()+100000000ull);
}
void frame(bool playing, double, play::GameFrame *) { g.playing = playing; }
void game_frame(::Ctx *c) {
    if (!xr::wanted())
        return;
    const uint64_t now = qpc::now_ns();
    g.scene.count = 0;
    g.scene.external_picture = false;
    std::fill(std::begin(g.scene.picture_rect), std::end(g.scene.picture_rect), 0.f);
    g.scene.preserved_count = 0;
    const auto head = xr::head_view();
    const auto left = xr::hand_view(0), right = xr::hand_view(1);
    auto animated_left = left, animated_right = right;
    for (int h = 0; h < 2; ++h) {
        auto& hand = h ? animated_right : animated_left;
        const auto bag = vr_inventory::panel();
        if (vr_handset::holding_hand() == h || (bag.active && bag.hand == h) || vr_photo::holding_hand() == h) {
            hand.trigger = .15f;
            hand.squeeze = .65f;
        }
    }
    vr_hand_mesh::animate(now, animated_left, animated_right);
    const HandFrame left_frame = hand_frame(left, 0), right_frame = hand_frame(right, 1);
    for(int h=0;h<2;++h) {
        const auto &f=h?right_frame:left_frame;const auto &hv=h?right:left;
        const V tip=index_tip(f,hv.trigger);const float point[]={tip.x,tip.y,tip.z};
        vr_handset::fingertip(h,point,f.valid);
        vr_inventory::fingertip(h,point,f.valid);
    }
    const uint64_t character = guest::deref(guest::deref(g.base + layout::kPlayerManager) + layout::kManagerPlayer);
    const uint64_t action_component=guest::deref(character+layout::kAction);
    const uint16_t current_action=guest::ok(action_component,layout::kActionId+2)?guest::rd<uint16_t>(action_component+layout::kActionId):0;
    const bool ability=current_action>=layout::kFirstMoveAction&&current_action<=layout::kLastMoveAction;
    const bool active =
        xr::running() && head.valid && (g.playing || ((g.tilling || ability || vr_placement::animating()) && play_follow_live())) && settings::get_bool(settings::Key::VrFirstPerson) && !vr_handset::active() && !vr_photo::active() && !vr_inventory::busy() && !menu_has_selection() && !vr_avatar::swimming();
    if (!active) {
        if (!head.valid) g.tool_on[0] = g.tool_on[1] = false;
        reset_interaction();
        // menus and conversations (the game does not count those as play): no hands, but the 2D layer still floats in the world
        const bool sheet = xr::running() && head.valid && (settings::get_bool(settings::Key::VrFirstPerson) || vr_menu::active()) &&
                           (settings::get_bool(settings::Key::VrFloatingHud) || vr_handset::active() || vr_inventory::panel().active ||
                            vr_inventory::hide_models() || vr_photo::active());
        static int was = -1;
        if (was != (sheet ? 1 : 0)) NXLOG_I("vr", "floating HUD %s (menu or conversation)", sheet ? "on" : "off");
        was = sheet ? 1 : 0;
        g.scene.count = 0;
        std::fill(std::begin(g.scene.picture_rect), std::end(g.scene.picture_rect), 0.f);
        g.scene.preserved_count = 0;
        if (sheet) {
            float hud[4];
            hud_band(hud);
            std::copy(hud, hud + 4, g.scene.picture_rect + 4);
            hud_sheet(head, now, hud, nullptr);
            if ((vr_dialogue::active() || vr_handset::active() || vr_inventory::panel().active || vr_photo::active()) &&
                !vr_avatar::swimming() && vr_avatar::hands_visible()) {
                if(left_frame.valid)held_glove(left_frame,left);
                if(right_frame.valid)held_glove(right_frame,right);
            }
        } else {
            g.ui_placed = false;
        }
        if (vr_camera::first_person_active() && !vr_handset::active() && !vr_photo::active() &&
            !vr_inventory::busy() && !vr_avatar::swimming())
            vr_placement::draw_drop(g.scene);
        xr::set_spatial_scene(g.scene);
        ui_layer::set_background_region(0, {});
        const float *r = g.scene.picture_rect + 4;
        ui_layer::set_background_region(1, (vr_handset::active() || vr_inventory::panel().active || vr_photo::active()) ? ui_layer::Region{0,0,1,1} : (r[2] > 0 ? ui_layer::Region{r[0], r[1], r[2], r[3]} : ui_layer::Region{}));
        return;
    }
    if (head.reference_epoch != g.epoch) {
        g.epoch = head.reference_epoch;
        g.tool_on[0] = g.tool_on[1] = false;
        reset_interaction();
        g.vine_start = 0;
    }
    vr_feedback::draw(g.scene);
    vr_feeding::draw(g.scene, left, right);
    vr_placement::draw(g.scene);
    vr_petting::draw(g.scene);
    const uint8_t skill = guest::ok(character + kSelectedSkill, 1) ? guest::rd<uint8_t>(character + kSelectedSkill) : 0;
    if (skill != g.skill) NXLOG_I("vr", "selected move %u", skill);
    g.skill = skill;
    const bool cutting = skill == kCutSkill, leafage = skill == kLeafageSkill, smashing = skill == kSmashSkill;
    const bool tilling = skill == layout::kRototillerSkill;
    const bool morphing = cutting || leafage || smashing || tilling;
    {   // Toggle edges belong to the tool until switched off; reach zones cannot steal that edge.
        static uint64_t last = now;
        const float dt = std::min(static_cast<float>(now - last) * 1e-9f, .1f);
        last = now;
        for (int h = 0; h < 2; ++h) {
            const xr::HandView &hv = h ? right : left;
            const bool held = hv.squeeze > (g.tool_grip[h] ? .35f : .65f);
            if (!morphing || !hv.grip.valid) g.tool_on[h] = false;
            const bool toggle = settings::get_bool(settings::Key::VrGripToggle);
            if (!settings::get_bool(settings::Key::VrWhipCast))
                g.tool_on[h] = false;
            if (!toggle && settings::get_bool(settings::Key::VrWhipCast))
                g.tool_on[h] = morphing && hv.grip.valid && held && !hand_captured(h);
            if (toggle && settings::get_bool(settings::Key::VrWhipCast) && morphing && hv.grip.valid && held && !g.tool_grip[h] &&
                !hand_captured(h)) {
                g.tool_on[h] = !g.tool_on[h];
                g.swing_time[h] = g.lash_ns[h] = 0;
                g.punch_ready[h] = true;
                if (g.pulse_hand == h) g.pulse_until = 0;
                xr::haptic(h, g.tool_on[h] ? .18f : .08f, .025f);
                NXLOG_I("vr", "hand %d tool %s", h, g.tool_on[h] ? "on" : "off");
            }
            g.tool_grip[h] = held;
            if (hand_captured(h)) {
                g.tool_on[h]=false;g.morph[h]=0;g.lash_ns[h]=0;
                if(g.pulse_hand==h)g.pulse_until=0;
            }
            const bool claws = morphing && g.tool_on[h];
            g.morph[h] = std::clamp(g.morph[h] + (claws ? dt : -dt) / .35f, 0.f, 1.f);
        }
    }
    if (settings::get_bool(settings::Key::VrHands) && vr_avatar::hands_visible() && !vr_inventory::hide_models()) {
        for (int h = 0; h < 2; ++h) {
            const HandFrame &f = h ? right_frame : left_frame;
            const float m = g.morph[h];
            if (m < .5f || !leafage) g.vine_live[h] = false;
            if (!f.valid) continue;
            if (m <= 0) {
                if (vr_feeding::captured(h)) {
                    auto holding = f;
                    holding.index_curl = .32f; holding.fingers_curl = .48f; holding.animated = true;
                    glove(holding, h ? right : left);
                } else glove(f, h ? right : left);
                continue;
            }
            if (m < .5f) glove(f, h ? right : left, 1 - 1.6f * m);
            else if (cutting) blade(f, (m - .5f) * 2);
            else if (leafage) vine(f, h, (m - .5f) * 2, now);
            else if (smashing) boxing_glove(f,h,(m-.5f)*2);
            else if (tilling)
                vr_rototiller::draw(g.scene, f.origin, hand_dir(f, {1, 0, 0}) * f.size, hand_dir(f, {0, 1, 0}) * f.size,
                                    hand_dir(f, {0, 0, 1}) * f.size, h, (m - .5f) * 2,
                                    settings::get_bool(settings::Key::VrExpressiveHands) ? f.index_curl : 0);
            // the blob: swells while the hand melts, shrinks as the blade forms
            const float blob = (m < .5f ? m * 2 : (1 - m) * 2) * .30f * f.size;
            if (blob > .002f) {
                xr::EyeView at{};
                at.pos[0] = 0, at.pos[1] = 0, at.pos[2] = 0;
                ball(at, hand_point(f, {0, .35f, .02f}), {blob, blob * .9f, blob}, kDitto);
            }
        }
    }
    const bool wrist = settings::get_bool(settings::Key::VrWrist) && left_frame.valid && !vr_inventory::hide_models();
    std::fill(std::begin(g.scene.picture_rect), std::end(g.scene.picture_rect), 0.f);
    g.scene.preserved_count = 0;
    // the HUD rects in the square render, moved by the user's whole-HUD inset; a rect is lifted only while its wrist is drawn
    const auto lift = [&](int k, const float *native) {
        const float scale = static_cast<float>(settings::get_double(settings::Key::VrHudScale));
        float *r = g.scene.picture_rect + 4 * k;
        r[0] = .5f + (native[0] - .5f) * scale;
        r[1] = .5f + (native[1] - .5f) * scale;
        r[2] = native[2] * scale;
        r[3] = native[3] * scale;
    };
    const bool sheet = (settings::get_bool(settings::Key::VrFloatingHud) || vr_handset::active() || vr_inventory::panel().active || vr_inventory::hide_models() || vr_photo::active());
    Watch w{};
    if (wrist) {
        // Smartwatch scrolling: rest the right index fingertip on the face and slide it toward the fingers (next move) or the elbow
        // (previous move); every 2 cm of slide is one step, with a tick on the right controller.
        w = watch_pose(left_frame, 0);
        static vr_recenter::Hold recenter;
        const V rec = w.center - w.up * (w.radius * 2.f);
        bool on_recenter = false;
        if (right_frame.valid && left_frame.valid && settings::get_bool(settings::Key::VrWatchRecenter)) {
            const V d = index_tip(right_frame, right.trigger) - rec;
            on_recenter = std::fabs(dot(d, w.right)) < .018f && std::fabs(dot(d, w.up)) < .012f && dot(d, w.normal) > -.012f &&
                          dot(d, w.normal) < .018f && dot(w.normal, norm(vec(head.center) - rec)) > .1f;
        }
        if (recenter.update(on_recenter, head.reference_epoch, now)) {
            vr_camera::recenter();
            g.ui_placed = false;
            xr::haptic(1, .25f, .05f);
            notices::post("vr-recenter", "Standing position and eye height recentered.", 3);
        }
        if (settings::get_bool(settings::Key::VrWatchRecenter)) {
            spatial::MeshWriter writer(g.scene);
            writer.rounded_box(rec, w.right, w.up, .036f, .023f, .003f, .006f, on_recenter ? V{.04f, .4f, .25f} : V{.02f, .06f, .08f});
            vr_widgets::text(g.scene, rec - w.right * .011f + w.up * .004f + w.normal * .003f, w.right, w.up, .0013f, "REC");
            const float progress = std::clamp(recenter.progress(now), 0.f, 1.f);
            if (progress > 0)
                writer.quad(rec - w.up * .008f + w.normal * .003f, w.right, w.up, .030f * progress, .002f, {.2f, 1, .5f});
        }
        bool on_face = false;
        float x = 0;
        if (right_frame.valid) {
            const V delta = index_tip(right_frame, right.trigger) - w.center;
            const float depth = dot(delta, w.normal);
            x = dot(delta, w.right);
            const float y = dot(delta, w.up);
            on_face = depth > -.015f && depth < .025f && x * x + y * y < (w.radius * 1.7f) * (w.radius * 1.7f) &&
                      dot(w.normal, norm(vec(head.center) - w.center)) > .1f;
        }
        if (on_recenter || (tilling && (g.tool_on[0] || g.tool_on[1])))
            on_face = false;
        if (on_face && !g.touching) {
            g.touching = true;
            g.swipe_x = x;
            xr::haptic(1, .05f, .01f);
        } else if (!on_face) {
            g.touching = false;
        }
        constexpr float kStep = .02f;
        if (g.touching && std::fabs(x - g.swipe_x) > kStep && now >= g.cooldown) {
            const bool next = x > g.swipe_x;
            pulse(hid::btn(next ? hid::kBtnRight : hid::kBtnLeft), now);
            g.swipe_x += next ? kStep : -kStep;
            g.cooldown = now + 180000000ull;
            g.whip_armed = false;
            xr::haptic(1, .12f, .02f);
            NXLOG_I("vr", "wrist swipe: %s", next ? "next move" : "previous move");
        }
        watch(left_frame, w, g.touching);
        lift(0, kWheelRect);
    } else {
        g.touching = false;
    }
    uint64_t capture = g.touching ? hid::btn(hid::kBtnZR) : 0;
    for (int h = 0; h < 2; ++h)
        if (morphing && settings::get_bool(settings::Key::VrWhipCast) && !hand_captured(h))
            capture |= hid::btn(h ? hid::kBtnR : hid::kBtnL);
    // Cut by swinging: a fast swing of either hand while it is a blade uses the move.
    for (int h = 0; h < 2; ++h) {
        const xr::HandView &hv = h ? right : left;
        if (!g.playing || tilling || !morphing || !settings::get_bool(settings::Key::VrWhipCast) || hand_captured(h) || !g.tool_on[h] || g.morph[h] < .5f || !hv.grip.valid) {
            g.punch_ready[h] = true;
            g.swing_time[h] = 0;
            continue;
        }
        const V p = vec(hv.grip.pos);
        if (smashing && !g.punch_ready[h] && dot(p-g.punch_contact[h],g.punch_direction[h]) < -.045f) g.punch_ready[h]=true;
        const double dt = g.swing_time[h] ? static_cast<double>(now - g.swing_time[h]) * 1e-9 : 0;
        if (dt > .003 && dt < .1 && now >= g.cut_cooldown) {
            const V v = (p - g.swing_prev[h]) * static_cast<float>(1 / dt);
            const float speed = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
            float smash_target[3],world_hand[3],world_eye[3],world_direction[3];
            // Gestures activate the block selected by head look, independent of a resting controller's downward aim.
            const V forward=rotate(head.quat,{0,0,-1});
            const bool ray=vr_camera::aim_ray(world_eye,world_direction,true);
            bool contact=!smashing;
            if(smashing&&speed>.01f&&ray&&aim::vr_target(smash_target,world_eye,world_direction)&&vr_camera::reference_point(hv.grip.pos,hv.grip.reference_epoch,world_hand)) {
                float distance2=0;
                for(int k=0;k<3;++k) {const float d=std::max(0.f,std::fabs(world_hand[k]-smash_target[k])-50.f);distance2+=d*d;}
                const V ahead=p+v*(.1f/speed);
                const float reference_ahead[3]={ahead.x,ahead.y,ahead.z};float world_ahead[3];
                if(vr_camera::reference_point(reference_ahead,hv.grip.reference_epoch,world_ahead)) {
                    float toward=0,velocity2=0,target2=0;
                    for(int k=0;k<3;++k) {const float a=world_ahead[k]-world_hand[k],b=smash_target[k]-world_hand[k];toward+=a*b;velocity2+=a*a;target2+=b*b;}
                    contact=distance2<24.f*24.f&&toward>.2f*std::sqrt(velocity2*target2);
                }
            }
            if (contact && (!smashing || g.punch_ready[h]) && speed > vr_value("cut_speed", 1.8, 0.8, 5.0)) {
                if(smashing) aim::begin_vr_strike(now,smash_target,world_eye,world_direction);
                pulse(hid::btn(hid::kBtnZR), now,h);
                if (leafage) {
                    // The native move and the visible lash share the head-selected ray, held at action start.
                    g.lash_target_valid[h] = ray&&aim::begin_vr_strike(now,g.lash_target[h],world_eye,world_direction);
                    if(g.lash_target_valid[h]) {
                        // Stop on the near face instead of passing through the middle of the block.
                        float extent=0;
                        for(int i=0;i<3;++i)extent=std::max(extent,std::fabs(world_eye[i]-g.lash_target[h][i]));
                        if(extent>50)for(int i=0;i<3;++i)g.lash_target[h][i]+=(world_eye[i]-g.lash_target[h][i])*(50.f/extent);
                    }
                    g.lash_ns[h] = now;
                    g.lash_dir[h] = norm(forward);
                }
                g.cut_cooldown = now + (smashing ? 120000000ull : 450000000ull);
                if(smashing) {g.punch_ready[h]=false;g.punch_contact[h]=p;g.punch_direction[h]=norm(v);g.pulse_until=now+50000000ull;}
                if (smashing)
                    vr_feedback::strike(smash_target);
                xr::haptic(h, (smashing ? .6f : .35f) * static_cast<float>(settings::get_double(settings::Key::VrHapticStrength)), .05f);
                NXLOG_I("vr", "gesture %s: %s swing %.1f m/s", cutting ? "cut" : smashing ? "rock smash" : "leafage", h ? "right" : "left", static_cast<double>(speed));
            }
        }
        g.swing_prev[h] = p;
        g.swing_time[h] = now;
    }
    const uint16_t action=current_action;
    if(g.action!=action) NXLOG_I("vr","diagnostic native action %u",action);
    g.action = action;
    const bool whip_controls =
        settings::get_bool(settings::Key::VrWhipCast) && play_camera_free() && right.grip.valid && !g.touching && !morphing && !hand_captured(1);
    if (whip_controls) {
        capture |= hid::btn(hid::kBtnR);
        const bool held = right.squeeze > .65f;
        if(held && !g.grip_was) { g.grip_start = now; g.grip_cast = false; }
        if(!held && g.grip_was && !g.grip_cast && now-g.grip_start<300000000ull) pulse(hid::btn(hid::kBtnR), now);
        g.grip_was=held;
    } else { g.grip_was=false; }
    if (right.grip.valid) {
        const V relative = vec(right.grip.pos) - vec(head.center);
        V forward = rotate(head.quat, {0, 0, -1});
        forward.y = 0;
        forward = norm(forward);
        const float reach = dot(relative, forward);
        const double dt = g.time ? static_cast<double>(now - g.time) * 1e-9 : 0;
        const bool allowed =
            whip_controls && now >= g.cooldown && right.squeeze > .65f;
        if (!allowed) {
            g.whip_armed = false;
            g.cast_start = 0;
        } else {
            if (!g.whip_armed && reach < .28f) {
                g.whip_armed = true;
                g.pull = reach;
                g.cast_start = now;
            }
            if (g.whip_armed) {
                g.pull = std::min(g.pull, reach);
                const float speed = dt > .003 && dt < .1 ? dot(relative - g.previous, forward) / static_cast<float>(dt) : 0;
                if (now - g.cast_start > 1200000000ull)
                    g.whip_armed = false;
                else if (reach - g.pull > .15f && speed > 1.2f) {
                    pulse(hid::btn(hid::kBtnZR), now);
                    g.cooldown = now + 900000000ull;
                    g.whip_armed = false;
                    g.grip_cast = true; xr::haptic(1, .18f, .03f);
                    NXLOG_I("vr", "gesture cast: forward whip");
                }
            }
        }
        g.previous = relative;
        g.time = now;
    } else {
        g.time = 0;
        g.whip_armed = false;
    }
    {
        static int was = -1;
        if (was != (sheet ? 1 : 0)) NXLOG_I("vr", "floating HUD %s (play)", sheet ? "on" : "off");
        was = sheet ? 1 : 0;
    }
    if (sheet) {   // the rest of the 2D layer floats in the world, minus the wheel the watch already shows
        float hud[4];
        hud_band(hud);
        std::copy(hud, hud + 4, g.scene.picture_rect + 4);
        hud_sheet(head, now, hud, wrist ? g.scene.picture_rect : nullptr);
    } else {
        g.ui_placed = false;
    }
    uint64_t buttons=now < g.pulse_until ? g.pulse : 0;
    vr_inventory::merge_input(buttons,capture);
    vr_photo::merge_input(buttons,capture);
    vr_handset::merge_input(buttons,capture);
    vr_feeding::merge_input(buttons, capture);
    vr_placement::merge_input(buttons, capture);
    vr_watering::merge_input(buttons, capture);
    vr_dialogue::merge_input(buttons, capture);
    buttons |= vr_breath::buttons() | vr_headbutt::buttons();
    const bool tiller = g.tiller.update(now,head,left,right,tilling && !g.touching && !hand_captured(0) && !hand_captured(1) &&
        g.tool_on[0] && g.tool_on[1] && g.morph[0]>.75f && g.morph[1]>.75f && settings::get_bool(settings::Key::VrWhipCast));
    if(!tiller) g.tiller_next=0;
    if(tiller && now>=g.tiller_next) {pulse(hid::btn(hid::kBtnZR),now);buttons|=hid::btn(hid::kBtnZR);g.tiller_next=now+850000000ull;}
    if(tiller!=g.tilling) {g.tilling=tiller;if(tiller){xr::haptic(0,.22f,.035f);xr::haptic(1,.22f,.035f);}NXLOG_I("vr","rototiller gesture: %s",tiller?"rolling":"released");}
    xr::spatial_input(buttons,capture,now + 150000000ull);
    xr::set_spatial_scene(g.scene);
    for (int k = 0; k < 2; ++k) {   // the lifted HUD pieces are painted over with the world behind them in the eye images
        const float *r = g.scene.picture_rect + 4 * k;
        const float margin = r[2] > 0 ? .003f : 0;
        ui_layer::set_background_region(k, {r[0] - margin, r[1] - margin, r[2] + 2 * margin, r[3] + 2 * margin});
    }
}
void install(const FeatureInstall& in) {
    vr_world_labels::install();
    g.base = in.base;
    (void)vr_tool_mesh::boxing();
    (void)vr_tool_mesh::rototiller(0);
}
void remove() {
    g.tool_on[0] = g.tool_on[1] = false;
    g.scene.count = 0;
    xr::set_spatial_scene(g.scene);
    ui_layer::set_background_region(0, {}), ui_layer::set_background_region(1, {});
    reset_interaction();
    g.playing = false;
    g.vine_start = 0;
}
} // namespace
bool vr_hands::tool_active(int hand) { return hand >= 0 && hand < 2 && g.tool_on[hand]; }
const Feature kVrHandsFeature = {.name = "vr_hands", .install = &install, .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
