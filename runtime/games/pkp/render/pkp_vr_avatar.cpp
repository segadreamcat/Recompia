// SPDX-License-Identifier: GPL-3.0-or-later
// The character's native fade component hides every body part together without changing gameplay visibility reasons.
#include "render/pkp_vr_avatar.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "nxrt/log.h"
#include <cmath>

namespace nxrt::games::pkp {
namespace {
constexpr uint64_t kFade = 0x1860, kFadeTarget = 0x27caac, kVisibilityReasons = 0x241c;
struct State {
    uint64_t base = 0, owned = 0;
    uint8_t alpha = 255;
    uint16_t glide_form = 0;
    bool glide_pending = false;
} g;
void install(const FeatureInstall &in) {
    g = {};
    g.base = in.base;
}
void remove() {
    if (guest::ok(g.owned, kFade + 16)) {
        guest::wr<uint8_t>(g.owned + kFade + 12, 0);
        guest::wr<uint8_t>(g.owned + kFade + 13, g.alpha);
    }
    g = {};
}
void fade(::Ctx *c, uint64_t player, uint8_t alpha) {
    const ::Ctx saved = *c;
    c->v[0].f[0] = 0.f;
    guest::call(c, g.base + kFadeTarget, player + kFade, alpha, 0, 0, 0, (c->x[31] - 0x400) & ~uint64_t{15});
    *c = saved;
}
bool native_hidden(uint64_t player) {
    return (guest::rd<uint8_t>(player + kVisibilityReasons) & 0xfc) || guest::rd<uint8_t>(player + kVisibilityReasons + 1) ||
           (guest::rd<uint8_t>(player + kVisibilityReasons + 2) & 3);
}
uint16_t form() {
    const auto player = guest::deref(guest::deref(g.base + layout::kPlayerManager) + layout::kManagerPlayer);
    return guest::ok(player + layout::kPlayerForm, 2) ? guest::rd<uint16_t>(player + layout::kPlayerForm) : 0;
}
void frame(::Ctx*) {
    const auto player = guest::deref(guest::deref(g.base + layout::kPlayerManager) + layout::kManagerPlayer);
    const auto action = guest::deref(player + layout::kAction);
    const uint16_t id = guest::ok(action + layout::kActionId, 2) ? guest::rd<uint16_t>(action + layout::kActionId) : 0;
    const auto current = form();
    if (id == layout::kGlideAction) g.glide_pending = true;
    if (g.glide_pending && current > 1 && current != 31 && current != layout::kRolloutForm && current != 296) {
        g.glide_form = current; g.glide_pending = false;
    }
    if (!current || (current == 1 && id != layout::kGlideAction)) { g.glide_form = 0; g.glide_pending = false; }
}
}
bool vr_avatar::gliding() { return g.glide_form && form() == g.glide_form; }
bool vr_avatar::rolling() { return form() == layout::kRolloutForm; }
bool vr_avatar::body_visible() { return form() > 1; }
bool vr_avatar::riding() { return swimming() || gliding(); }
bool vr_avatar::hands_visible() {
    const auto player = guest::deref(guest::deref(g.base + layout::kPlayerManager) + layout::kManagerPlayer);
    return guest::ok(player + layout::kPlayerForm, 2) && guest::rd<uint16_t>(player + layout::kPlayerForm) == layout::kDittoHumanForm &&
           !native_hidden(player);
}
bool vr_avatar::swimming(float *heading) {
    const uint64_t manager = guest::deref(g.base + layout::kPlayerManager);
    const uint64_t player = guest::deref(manager + layout::kManagerPlayer);
    // Native virtual +0x1d0 reads the current form; 31 is Surf, 1 is the human Ditto form.
    if (!guest::ok(player, 0x5a46) || guest::rd<uint16_t>(player + layout::kPlayerForm) != 31)
        return false;
    if (heading) {
        uint64_t source = player + layout::kHeading;
        if (!guest::rd<uint32_t>(player + layout::kPlayerMode) && !guest::rd<uint8_t>(player + layout::kPlayerModeByte)) {
            const uint64_t save = guest::deref(g.base + layout::kSaveRoot);
            if (guest::ok(save + layout::kSaveHeading, sizeof(float)))
                source = save + layout::kSaveHeading;
        }
        const float value = guest::rd<float>(source);
        *heading = std::isfinite(value) ? value : 0;
    }
    return true;
}
void vr_avatar::update(::Ctx *c, bool hide) {
    const uint64_t mgr = guest::deref(g.base + layout::kPlayerManager);
    const uint64_t player = guest::deref(mgr + layout::kManagerPlayer);
    if (!guest::ok(player, kVisibilityReasons + 3)) {
        g.owned = 0;
        return;
    }
    if (g.owned && g.owned != player)
        g.owned = 0;
    if (hide) {
        if (!g.owned) {
            g.owned = player;
            g.alpha = guest::rd<uint8_t>(player + kFade + 13);
            fade(c, player, 0);
            NXLOG_I("vr", "first-person avatar: native body fade enabled");
        } else if (guest::rd<uint8_t>(player + kFade + 13) &&
                   (guest::rd<uint8_t>(player + kFade + 12) != 2 || guest::rd<uint8_t>(player + kFade + 14) != 0))
            fade(c, player, 0);
    } else if (g.owned) {
        if (!native_hidden(player))
            fade(c, player, g.alpha);
        g.owned = 0;
    }
}
const Feature kVrAvatarFeature = {.name = "vr_avatar", .install = &install, .remove = &remove, .game_frame = &frame};
} // namespace nxrt::games::pkp
