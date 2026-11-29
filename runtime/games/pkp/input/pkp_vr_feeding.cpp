// SPDX-License-Identifier: GPL-3.0-or-later
// A deliberate food offer runs the ordinary held-item feed command, including
// bag consumption, the eating reaction and the game's story notification.
#include "input/pkp_vr_feeding.h"
#include "core/pkp_items.h"
#include "core/pkp_resident_census.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_hand_mesh.h"
#include "render/pkp_vr_hands.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_photo.h"
#include "ui/pkp_menu.h"
#include "ui/pkp_vr_widgets.h"
#include <atomic>
namespace nxrt::games::pkp {
namespace {
using namespace spatial;
struct State {
    uint64_t base = 0, last_feed = 0;
    bool trigger = false, grip = false, offering = false, owned = false;
    int slot = -1;
    uint32_t food = 0;
    std::string name;
    std::atomic<bool> playing{false};
} g;
uint64_t player() { return guest::deref(guest::deref(g.base + layout::kPlayerManager) + layout::kManagerPlayer); }
uint64_t local(::Ctx* c, uint64_t actor) {
    const uint64_t fn = guest::deref(guest::deref(actor) + layout::kLocalPlayerVslot);
    return guest::ok(fn, 4) ? guest::call(c, fn, actor) : 0;
}
uint64_t slot(::Ctx* c, uint64_t owner, int index) {
    return owner && index >= 0 && index < 120 ? guest::call(c, g.base + layout::kFeedSlot, owner, index) : 0;
}
bool food(::Ctx* c, uint64_t item, uint32_t* id = nullptr) {
    if (!guest::ok(item, 16))
        return false;
    const uint64_t payload = guest::rd<uint64_t>(item + 8);
    const uint32_t value = items::id_of(payload);
    if (!value || !items::count_of(payload))
        return false;
    const uint64_t record = items::record(c, g.base, value);
    if (!guest::ok(record + layout::kItemCategory, 1) || guest::rd<uint8_t>(record + layout::kItemCategory) != 7)
        return false;
    if (id)
        *id = value;
    return true;
}
bool choose(::Ctx* c) {
    const uint64_t owner = local(c, player());
    for (int n = 1; n <= 120; ++n) {
        const int i = (g.slot + n + 120) % 120;
        uint32_t id;
        if (food(c, slot(c, owner, i), &id)) {
            g.slot = i;
            g.food = id;
            g.name = items::name(c, g.base, id);
            notices::post(
                "vr-food",
                "Offering " + g.name +
                    ". Hold left trigger, reach to the creature, then click grip to feed one. Release and hold again to cycle food.",
                8);
            return true;
        }
    }
    notices::post("vr-food", "No food in your bag.", 3);
    return false;
}
bool feed(::Ctx* c, uint64_t actor) {
    const uint64_t p = player(), component = guest::deref(p + layout::kAction), owner = local(c, p);
    uint32_t id;
    if (!guest::ok(component, layout::kActionId + 2) || guest::rd<uint16_t>(component + layout::kActionId) ||
        guest::deref(component + layout::kActionOwner) != p || !food(c, slot(c, owner, g.slot), &id) || id != g.food)
        return false;
    if (!guest::ok(actor + layout::kActorId, 2))
        return false;
    const uint32_t data = static_cast<uint32_t>(guest::call(c, g.base + layout::kActorDataId, actor + layout::kActorId));
    if (data < 1 || data > 1023)
        return false;
    const uint64_t manager = guest::deref(g.base + layout::kPlayerManager);
    uint64_t node = guest::deref(manager + layout::kResidentLists + data * 8), selected = 0;
    // Native feed picks the first ordinary resident of this species. Never let
    // another duplicate turn a close physical offer into a remote feed.
    for (int n = 0; n < 128 && node; ++n, node = guest::deref(node + 8)) {
        const uint64_t a = guest::deref(node);
        if (!guest::ok(a, layout::kResidentKind + 2))
            continue;
        const uint16_t kind = guest::rd<uint16_t>(a + layout::kResidentKind);
        if (guest::rd<uint8_t>(a + layout::kResidentState) != 8 && !(kind >= 0x400 && kind < 0x416)) {
            selected = a;
            break;
        }
    }
    if (selected != actor)
        return false;
    const uint64_t params = (c->x[31] - 0x100) & ~uint64_t{15};
    if (!guest::ok(params, 32))
        return false;
    const uint32_t args[] = {data, static_cast<uint32_t>(g.slot), 0, 0, 3, 0, 0, 0};
    std::memcpy(reinterpret_cast<void*>(params), args, sizeof args);
    return guest::call(c, g.base + layout::kFeedExecute, 0, component, params, 0, 0, (c->x[31] - 0x400) & ~uint64_t{15}) != 0;
}
void frame(bool playing, double, play::GameFrame*) { g.playing = playing; }
void game_frame(::Ctx* c) {
    if (!xr::wanted()) {
        g.owned = g.offering = false;
        return;
    }
    const auto hand = xr::hand_view(0);
    const bool trigger = hand.trigger > .65f, grip = hand.squeeze > .65f;
    const bool usable = xr::running() && g.playing && vr_camera::first_person_active() &&
                        settings::get_bool(settings::Key::VrHandFeeding) && hand.grip.valid && !menu_has_selection() &&
                        !vr_avatar::swimming() && !vr_inventory::busy() && !vr_handset::busy() && !vr_photo::active() &&
                        !vr_hands::tool_active(0);
    if (!usable) {
        if (!trigger)
            g.owned = false;
        g.offering = false;
        g.trigger = trigger;
        g.grip = grip;
        return;
    }
    const auto head = xr::head_view();
    const auto hand_frame = vr_hand_mesh::frame(hand, 0);
    const bool palm_up = head.valid && dot(vr_hand_mesh::direction(hand_frame, {0, 0, 1}), Vec3{0, 1, 0}) > .4f &&
                         dot(vec(hand.grip.pos) - vec(head.center), rotate(head.quat, {0, 0, -1})) > .1f;
    if (trigger && !g.trigger && palm_up)
        g.owned = g.offering = choose(c);
    if (!trigger)
        g.owned = g.offering = false;
    const uint64_t now = qpc::now_ns();
    if (g.offering && grip && !g.grip && now - g.last_feed > 1500000000ull) {
        float point[3];
        resident_census::ActorPosition actors[64];
        uint64_t contact = 0;
        float nearest = 35.f * 35.f;
        if (vr_camera::reference_point(hand.grip.pos, hand.grip.reference_epoch, point)) {
            const size_t count = resident_census::actor_positions(c, g.base, actors, 64);
            for (size_t i = 0; i < count; ++i) {
                const auto& a = actors[i];
                const float dx = point[0] - a.position[0], dz = point[2] - a.position[2],
                            dy = point[1] - std::clamp(point[1], a.position[1] + 20.f, a.position[1] + 95.f),
                            d = dx * dx + dy * dy + dz * dz;
                if (d < nearest) {
                    nearest = d;
                    contact = a.actor;
                }
            }
        }
        if (contact) {
            if (feed(c, contact)) {
                g.last_feed = now;
                g.offering = false;
                xr::haptic(0, .35f * static_cast<float>(settings::get_double(settings::Key::VrHapticStrength)), .07f);
                notices::post("vr-food", "Food offered.", 3);
                NXLOG_I("vr", "physical feed: item %u, bag slot %d", g.food, g.slot);
            } else
                notices::post("vr-food", "Cannot feed this creature now. Try its normal Give Food interaction.", 3);
        }
    }
    g.trigger = trigger;
    g.grip = grip;
}
void install(const FeatureInstall& in) { g.base = in.base; }
void remove() {
    g.owned = g.offering = false;
    g.playing = false;
    g.base = 0;
}
} // namespace
bool vr_feeding::captured(int h) { return h == 0 && g.owned; }
void vr_feeding::merge_input(uint64_t&, uint64_t& capture) {
    if (g.owned)
        capture |= hid::btn(hid::kBtnZL) | hid::btn(hid::kBtnL);
}
void vr_feeding::draw(xr::SpatialScene& scene) {
    if (!g.offering)
        return;
    const auto head = xr::head_view(), hand = xr::hand_view(0).grip;
    if (!head.valid || !hand.valid)
        return;
    MeshWriter w(scene);
    const Vec3 right = rotate(head.quat, {1, 0, 0}), up = rotate(head.quat, {0, 1, 0}),
               p = vec(hand.pos) + rotate(hand.quat, {0, .04f, -.08f});
    w.rounded_box(p, right, up, .035f, .035f, .025f, .014f, {.95f, .43f, .1f});
    vr_widgets::text(scene, p - right * .045f + up * .05f, right, up, .0014f, "OFFER FOOD", {1, .8f, .3f});
    vr_widgets::text(scene, p - right * .075f - up * .025f, right, up, .0013f, g.name.substr(0, 22), {1, .9f, .6f});
}
const Feature kVrFeedingFeature = {
    .name = "vr_feeding", .install = &install, .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
