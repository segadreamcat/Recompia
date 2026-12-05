// SPDX-License-Identifier: GPL-3.0-or-later
// Tracked contact feedback. Creature state, friendship and native interaction controls are left to the game.
#include "render/pkp_vr_petting.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "core/pkp_resident_census.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_feeding.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/qpc.h"
#include "nxrt/spatial_mesh.h"
#include "nxrt/xr.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_hands.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_photo.h"
#include "ui/pkp_menu.h"
#include <algorithm>
#include <atomic>
#include <cmath>
namespace nxrt::games::pkp {
namespace {
struct State {
    uint64_t base = 0, sampled = 0, epoch = 0, feedback[2] = {}, touching[2] = {};
    std::atomic<bool> playing{false};
    bool previous_valid[2] = {};
    float previous[2][3] = {};
    resident_census::ActorPosition actors[64];
    size_t count = 0;
    uint64_t reaction = 0, previous_ns[2] = {};
    float heart[3] = {};
} g;
void frame(bool playing, double, play::GameFrame *) { g.playing = playing; }
void clear() {
    g.reaction = 0;
    g.count = 0;
    g.touching[0] = g.touching[1] = 0;
    g.previous_valid[0] = g.previous_valid[1] = false;
}
void game_frame(::Ctx *c) {
    if (!xr::wanted())
        return;
    if (!xr::running() || !g.playing || menu_has_selection() || vr_inventory::busy() || vr_handset::busy() || vr_photo::active() ||
        vr_avatar::body_visible() || !settings::get_bool(settings::Key::VrPetting) || !settings::get_bool(settings::Key::VrFirstPerson)) {
        clear();
        return;
    }
    const auto head = xr::head_view();
    if (!head.valid) {
        clear();
        return;
    }
    if (head.reference_epoch != g.epoch) {
        g.epoch = head.reference_epoch;
        clear();
    }
    const uint64_t now = qpc::now_ns();
    if (now - g.sampled > 50000000ull) {
        g.sampled = now;
        g.count = resident_census::actor_positions(c, g.base, g.actors, 64);
    }
    for (int hand = 0; hand < 2; ++hand) {
        const auto pose = xr::hand_view(hand);
        float point[3];
        if (!pose.grip.valid || vr_hands::tool_active(hand) || vr_feeding::captured(hand) ||
            !vr_camera::reference_point(pose.grip.pos, pose.grip.reference_epoch, point)) {
            g.touching[hand] = 0;
            g.previous_valid[hand] = false;
            continue;
        }
        uint64_t contact = 0;
        float nearest = 1e9f;
        for (size_t i = 0; i < g.count; ++i) {
            const auto &actor = g.actors[i];
            if (actor.actor == guest::deref(guest::deref(g.base + layout::kPlayerManager) + layout::kManagerPlayer))
                continue;
            // A forgiving contact capsule around a live creature. Geometry feedback is approximate, not a mesh collision query.
            float dx = point[0] - actor.position[0], dz = point[2] - actor.position[2];
            float dy = point[1] - std::clamp(point[1], actor.position[1] + 20.f, actor.position[1] + 95.f);
            const float d = dx * dx + dy * dy + dz * dz;
            if (d < 35.f * 35.f && d < nearest) {
                nearest = d;
                contact = actor.actor;
            }
        }
        float moved = 0;
        for (int j = 0; j < 3; ++j) {
            const float d = pose.grip.pos[j] - g.previous[hand][j];
            moved += d * d;

        }
        const float speed = std::sqrt(moved) / std::max(.001f, static_cast<float>(now - g.previous_ns[hand]) * 1e-9f);
        if (contact && now - g.feedback[hand] > 160000000ull &&
            (contact != g.touching[hand] || (g.previous_valid[hand] && speed > .025f && speed < 1.4f)) && pose.trigger < .2f &&
            pose.squeeze < .5f) {
            for (int j=0; j<3; ++j) g.previous[hand][j]=pose.grip.pos[j];
            bool scratch = false;
            for (size_t i = 0; i < g.count; ++i)
                if (g.actors[i].actor == contact) {
                    scratch = point[1] > g.actors[i].position[1] + 70.f;
                    if (settings::get_bool(settings::Key::VrPetReactions)) {
                        std::copy(g.actors[i].position, g.actors[i].position + 3, g.heart);
                        g.heart[1] += 115;
                        g.reaction = now;
                    }
                    break;
                }
            xr::haptic(hand, (scratch ? .20f : .10f) * static_cast<float>(settings::get_double(settings::Key::VrHapticStrength)),
                       scratch ? .022f : .045f);
            g.feedback[hand] = now;
        }
        std::copy(pose.grip.pos, pose.grip.pos + 3, g.previous[hand]);
        g.previous_ns[hand] = now;
        g.touching[hand] = contact;
        g.previous_valid[hand] = true;
    }
}
void install(const FeatureInstall &in) { g.base = in.base; }
void remove() { clear(); g.base=g.sampled=g.epoch=0; g.playing.store(false); }
} // namespace
void vr_petting::draw(xr::SpatialScene& scene) {
    using namespace spatial;
    const auto head = xr::head_view();
    const uint64_t age = qpc::now_ns() - g.reaction;
    if (!head.valid || !g.reaction || age > 650000000ull || !settings::get_bool(settings::Key::VrPetReactions))
        return;
    float ref[3];
    if (!vr_camera::world_point(g.heart, head.reference_epoch, ref))
        return;
    const Vec3 right = rotate(head.quat, {1, 0, 0}), up = rotate(head.quat, {0, 1, 0}),
               p = vec(ref) + Vec3{0, static_cast<float>(age) * 1e-9f * .12f, 0};
    const float scale = .0023f * (1 - static_cast<float>(age) / 1300000000.f);
    MeshWriter w(scene);
    for (int i = 0; i < 20; ++i) {
        auto at = [&](float t) {
            const float a = t * 6.2831853f;
            return p + right * (16 * std::pow(std::sin(a), 3) * scale) +
                   up * ((13 * std::cos(a) - 5 * std::cos(2 * a) - 2 * std::cos(3 * a) - std::cos(4 * a)) * scale);
        };
        w.triangle(p, at(i / 20.f), at((i + 1) / 20.f), {1, .2f, .45f});
    }
}
const Feature kVrPettingFeature = {
    .name = "vr_petting", .install = &install, .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
