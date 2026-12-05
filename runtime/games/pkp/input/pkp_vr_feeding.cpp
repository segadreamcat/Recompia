// SPDX-License-Identifier: GPL-3.0-or-later
// Physical food follows the native equipped stack. Mouth approaches request
// the ordinary Eat action; deliberate creature offers use the native feed command.
#include "input/pkp_vr_feeding.h"
#include "core/pkp_held_item.h"
#include "core/pkp_items.h"
#include "core/pkp_resident_census.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_food_gesture.h"
#include "input/pkp_aim.h"
#include "input/pkp_vr_inventory.h"
#include "input/pkp_vr_item_motion.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_food_mesh.h"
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
    uint64_t base = 0, last_feed = 0, refill_at = 0, bite_until = 0;
    bool eat_pending = false;
    uint32_t bite_food = 0, impact_food = 0;
    uint64_t impact_at = 0, impact_epoch = 0;
    float impact_point[3] = {}, impact_normal[3] = {};
    xr::HandView bite_pose;
    Vec3 bite_position{};
    bool grip = false, offering = false, owned = false, consumed = false;
    int hand = 1, pending_hand = -1;
    uint64_t epoch = 0, pulse_until = 0, pulse_buttons = 0;
    uint32_t packed = 0, count = 0;
    vr_feeding::MouthGesture mouth;
    vr_item_motion::Motion motion;
    xr::HandView throw_pose;
    bool world_flight = false;
    float flight_position[3] = {}, flight_velocity[3] = {};
    bool awaiting_debit = false;
    int slot = -1, resolved_slot = -1;
    uint32_t food = 0;
    std::string name;
    std::atomic<bool> playing{false};
} g;
Vec3 held_point(const xr::HandView& hand, int side) { return vr_food_mesh::held_point(g.food, hand, side); }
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
    const uint16_t action = guest::rd<uint16_t>(record + layout::kItemUseAction);
    if (action != layout::kEatFoodAction && action != layout::kEatMealAction)
        return false;
    if (id)
        *id = value;
    return true;
}
// Read the native held stack after the bag commits its temporary contents.
// Matching the getter's address avoids confusing offline, visiting and staged bags.
bool selected(::Ctx* c, int& index, uint64_t& value) {
    held_item::Stack stack;
    if (!held_item::selected(c, g.base, g.resolved_slot, stack))
        return false;
    g.resolved_slot = index = stack.index;
    value = stack.payload;
    return true;
}
bool feed(::Ctx* c, uint64_t actor) {
    const uint64_t p = held_item::player(g.base), component = guest::deref(p + layout::kAction), owner = held_item::local(c, g.base, p);
    uint32_t id;
    if (!guest::ok(component, layout::kActionId + 2) || guest::rd<uint16_t>(component + layout::kActionId) ||
        guest::deref(component + layout::kActionOwner) != p || !food(c, held_item::slot(c, g.base, owner, g.slot), &id) || id != g.food)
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
    const uint64_t now = qpc::now_ns();
    const auto head = xr::head_view();
    const bool usable = xr::wanted() && xr::running() && g.playing && vr_camera::first_person_active() &&
                        settings::get_bool(settings::Key::VrHandFeeding) && head.valid && !menu_has_selection() && !vr_avatar::body_visible() &&
                        !vr_inventory::busy() && !vr_handset::busy() && !vr_photo::active();
    if (!usable) {
        g.motion.last = 0;
        g.bite_until = 0;
        g.eat_pending = false;
        g.world_flight = false;
        g.offering = g.owned = false;
        g.mouth.reset();
        g.pulse_until = 0;
        g.grip = xr::hand_view(g.hand).squeeze > .65f;
        return;
    }
    if (g.epoch != head.reference_epoch) {
        g.mouth.reset();
        g.epoch = head.reference_epoch;
    }
    auto confirm_bite = [&]() {
        if (g.eat_pending && now >= g.last_feed && now - g.last_feed < 3000000000ull) {
            g.bite_food = g.food;
            g.bite_until = now + 280000000ull;
            g.bite_pose = xr::hand_view(g.hand);
            g.bite_position = held_point(g.bite_pose, g.hand);
        }
        g.eat_pending = false;
    };
    int index = -1;
    uint64_t value = 0;
    const bool have_stack = selected(c, index, value);
    if (!have_stack && g.count && g.eat_pending) {
        const uint64_t owner = held_item::local(c, g.base, held_item::player(g.base));
        const uint64_t item = held_item::slot(c, g.base, owner, g.slot);
        if (guest::ok(item, 16) && !items::count_of(guest::rd<uint64_t>(item + 8)))
            confirm_bite();
    }
    if (!have_stack || !food(c, held_item::slot(c, g.base, held_item::local(c, g.base, held_item::player(g.base)), index))) {
        g.slot = -1;
        g.count = 0;
        g.consumed = false;
        g.offering = g.owned = false;
        g.pulse_until = 0;
        g.mouth.reset();
        return;
    }
    if (g.awaiting_debit && now - g.last_feed > 3000000000ull)
        g.awaiting_debit = false;
    const uint32_t id = items::id_of(value), packed = static_cast<uint32_t>(value) & 0x7fffffff;
    g.pending_hand = held_item::picked_hand(now);
    const bool picked = g.pending_hand >= 0;
    const bool changed = picked || index != g.slot || packed != g.packed;
    // One visible unit follows the authoritative equipped stack. A confirmed
    // debit briefly removes that unit, then reveals the next remaining fruit.
    if (changed) {
        g.consumed = false;
        g.awaiting_debit = false;
        g.refill_at = 0;
    } else if (items::count_of(value) < g.count) {
        confirm_bite();
        g.consumed = true;
        g.refill_at = now + 350000000ull;
        g.mouth.reset();
    }
    if (g.consumed && g.refill_at && now >= g.refill_at) {
        g.consumed = false;
        g.refill_at = 0;
    }
    g.count = items::count_of(value);
    if (g.consumed) {
        g.awaiting_debit = false;
        g.motion.last = 0;
        g.owned = true;
        g.offering = false;
        g.pulse_until = 0;
        g.mouth.reset();
        g.grip = xr::hand_view(g.hand).squeeze > .65f;
        return;
    }
    if (changed || !g.offering) {
        if (picked)
            g.hand = g.pending_hand;
        g.pending_hand = -1;
        g.slot = index;
        g.food = id;
        g.packed = packed;
        if (changed) {
            vr_food_mesh::prepare(id);
            g.name = items::name(c, g.base, id);
            notices::post(
                "vr-food",
                "Holding " + g.name + ". Grip with the other hand to pass; hold then release grip to toss. Bring to your mouth to eat.", 5);
        }
        g.mouth.reset();
        g.grip = xr::hand_view(g.hand).squeeze > .65f;
    }
    const auto hv = xr::hand_view(g.hand);
    if (!hv.grip.valid || hv.grip.reference_epoch != head.reference_epoch || vr_hands::tool_active(g.hand)) {
        g.motion.last = 0;
        g.world_flight = false;
        g.owned = g.offering = false;
        g.mouth.reset();
        return;
    }
    g.owned = g.offering = true;
    Vec3 held = held_point(hv, g.hand), flight_start = held;
    if (settings::get_bool(settings::Key::VrTwoHandItems)) {
        const xr::HandView hands[] = {xr::hand_view(0), xr::hand_view(1)};
        Vec3 palms[] = {held_point(hands[0], 0), held_point(hands[1], 1)};
        Vec3 handles[] = {vec(hands[0].grip.pos), vec(hands[1].grip.pos)};
        bool valid[2], squeezed[2];
        for (int h = 0; h < 2; ++h) {
            valid[h] = hands[h].grip.valid && hands[h].grip.reference_epoch == head.reference_epoch && !vr_hands::tool_active(h);
            squeezed[h] = hands[h].squeeze > .65f;
        }
        if (changed || !g.motion.last)
            g.motion.reset(g.hand, held, head.reference_epoch, now, squeezed[0], squeezed[1]);
        if (g.motion.flying && g.world_flight) {
            float p[3], v[3], end[3];
            for (int i = 0; i < 3; ++i)
                end[i] = g.flight_position[i] + g.flight_velocity[i];
            if (vr_camera::world_point(g.flight_position, head.reference_epoch, p) &&
                vr_camera::world_point(end, head.reference_epoch, v)) {
                g.motion.position = g.motion.previous = vec(p);
                g.motion.velocity = vec(v) - vec(p);
            } else {
                g.motion.last = 0;
                g.world_flight = false;
            }
        }
        const bool was_flying = g.motion.flying;
        flight_start = g.motion.position;
        const int received = g.motion.update(palms, valid, squeezed, head.reference_epoch, now, hands[g.hand].grip.frame, handles);
        g.world_flight = false;
        if (g.motion.flying) {
            const auto p = g.motion.position, v = p + g.motion.velocity;
            const float point[] = {p.x, p.y, p.z}, end[] = {v.x, v.y, v.z};
            float velocity_end[3];
            if (vr_camera::reference_point(point, head.reference_epoch, g.flight_position) &&
                vr_camera::reference_point(end, head.reference_epoch, velocity_end)) {
                for (int i = 0; i < 3; ++i)
                    g.flight_velocity[i] = velocity_end[i] - g.flight_position[i];
                g.world_flight = true;
            }
        }
        if (!was_flying && g.motion.flying)
            g.throw_pose = hv;
        g.hand = g.motion.hand;
        held = g.motion.position;
        if (received >= 0) {
            g.mouth.reset();
            g.grip = squeezed[received];
            xr::haptic(received, .14f, .025f);
        }
        g.owned = !g.motion.flying;
    } else {
        g.motion.last = 0;
        g.motion.flying = false;
    }
    // Sweep the fruit's underside through the native terrain. Motion overwrites
    // its previous endpoint, so the start was retained before integration.
    if (g.motion.flying && !g.awaiting_debit) {
        const float support = vr_food_mesh::extent(g.food, g.throw_pose, g.hand, {0, 1, 0});
        const auto end = g.motion.position - Vec3{0, support, 0}, start = flight_start - Vec3{0, support, 0};
        const float a[] = {start.x, start.y, start.z}, b[] = {end.x, end.y, end.z};
        float world_a[3], world_b[3];
        if (vr_camera::reference_point(a, head.reference_epoch, world_a) &&
            vr_camera::reference_point(b, head.reference_epoch, world_b) &&
            aim::trace_segment(world_a, world_b, g.impact_point, g.impact_normal)) {
            g.impact_at = now;
            g.impact_epoch = head.reference_epoch;
            g.impact_food = g.food;
            g.world_flight = false;
            g.motion.reset(g.hand, held_point(xr::hand_view(g.hand), g.hand), head.reference_epoch, now);
            g.consumed = true;
            g.refill_at = now + 650000000ull;
            g.offering = false;
            g.owned = true;
            g.mouth.reset();
            xr::haptic(g.hand, .12f, .025f);
            NXLOG_I("vr", "food terrain impact: item %u at %.1f,%.1f,%.1f", g.food,
                    g.impact_point[0], g.impact_point[1], g.impact_point[2]);
            return;
        }
    }
    const auto owning = xr::hand_view(g.hand);
    const bool grip = owning.squeeze > .65f;
    const Vec3 mouth = vec(head.center) + rotate(head.quat, {0, -.08f, -.10f});
    const uint64_t component = guest::deref(held_item::player(g.base) + layout::kAction);
    const bool idle = guest::ok(component + layout::kActionId, 2) && !guest::rd<uint16_t>(component + layout::kActionId);
    const bool bite =
        g.mouth.update(!g.motion.flying && !g.awaiting_debit && idle && now - g.last_feed > 1500000000ull, length(held - mouth), now);
    if (bite) {
        // Native eat is requested here after validating this exact equipped stack.
        g.pulse_until = now + 120000000ull;
        g.pulse_buttons = hid::btn(hid::kBtnA);
        g.eat_pending = true;
        g.last_feed = now;
        xr::haptic(g.hand, .18f * static_cast<float>(settings::get_double(settings::Key::VrHapticStrength)), .04f);
    }
    if (((grip && !g.grip) || g.motion.flying) && !g.awaiting_debit && idle && now - g.last_feed > 1500000000ull) {
        const auto from_head = held - vec(head.center);
        auto forward = rotate(head.quat, {0, 0, -1});
        forward.y = 0;
        if (!g.motion.flying && length(forward) > .2f && dot(from_head, norm(forward)) < -.1f && from_head.y > -.8f && from_head.y < .3f) {
            g.pulse_until = now + 120000000ull;
            g.pulse_buttons = hid::btn(hid::kBtnB);
            g.mouth.reset();
            g.grip = grip;
            return;
        }
        float point[3];
        resident_census::ActorPosition actors[64];
        uint64_t contact = 0;
        float nearest = 35.f * 35.f;
        const float hp[] = {held.x, held.y, held.z};
        if (vr_camera::reference_point(hp, hv.grip.reference_epoch, point)) {
            const size_t count = resident_census::actor_positions(c, g.base, actors, 64);
            for (size_t i = 0; i < count; ++i) {
                const auto& a = actors[i];
                if (a.actor == held_item::player(g.base))
                    continue;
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
                g.eat_pending = false;
                g.last_feed = now;
                g.awaiting_debit = true;
                g.mouth.reset();
                xr::haptic(g.hand, .35f * static_cast<float>(settings::get_double(settings::Key::VrHapticStrength)), .07f);
                notices::post("vr-food", "Food offered.", 3);
                NXLOG_I("vr", "physical feed: item %u, bag slot %d", g.food, g.slot);
            } else
                notices::post("vr-food", "Cannot feed this creature now. Try its normal Give Food interaction.", 3);
        }
    }
    g.grip = grip;
}
void install(const FeatureInstall& in) { g.base = in.base; }
void remove() {
    g.owned = g.offering = false;
    g.playing = false;
    g.base = 0;
    g.slot = g.resolved_slot = -1;
    g.count = 0;
    g.consumed = false;
    g.pending_hand = -1;
    g.motion = {};
    g.awaiting_debit = false;
    g.bite_until = g.impact_at = 0;
    g.eat_pending = false;
    g.refill_at = 0;
    g.mouth.reset();
}
} // namespace
void vr_feeding::bag_pick(int hand) {
    if (hand < 0 || hand > 1)
        return;
    held_item::bag_pick(hand);
}
bool vr_feeding::captured(int h) { return h == g.hand && g.owned; }
void vr_feeding::merge_input(uint64_t& buttons, uint64_t& capture) {
    if (g.owned)
        capture |= hid::btn(g.hand ? hid::kBtnR : hid::kBtnL);
    if (g.offering && qpc::now_ns() < g.pulse_until)
        buttons |= g.pulse_buttons;
}
void vr_feeding::draw(xr::SpatialScene& scene, const xr::HandView& left, const xr::HandView& right_hand) {
    const auto now = qpc::now_ns();
    const auto impact_head = xr::head_view();
    if (g.impact_at && now >= g.impact_at && now - g.impact_at < 800000000ull && impact_head.valid &&
        impact_head.reference_epoch == g.impact_epoch) {
        float p[3], n[3], end[3];
        for (int i = 0; i < 3; ++i) end[i] = g.impact_point[i] + g.impact_normal[i];
        if (vr_camera::world_point(g.impact_point, g.impact_epoch, p) && vr_camera::world_point(end, g.impact_epoch, n))
            vr_food_mesh::splat(scene, g.impact_food, vec(p), norm(vec(n) - vec(p)), (now - g.impact_at) * 1e-9f);
    }
    if (qpc::now_ns() < g.bite_until) {
        const auto hand = xr::hand_view(g.hand);
        const auto head = xr::head_view();
        if (hand.grip.valid && head.valid && hand.grip.reference_epoch == g.bite_pose.grip.reference_epoch)
            vr_food_mesh::draw(scene, g.bite_food, g.bite_pose, g.hand, g.bite_position, true);
        return;
    }
    if (!g.offering)
        return;
    const auto head = xr::head_view();
    const auto& hv = g.hand ? right_hand : left;
    const auto hand = hv.grip;
    if (!head.valid || !hand.valid)
        return;
    const Vec3 right = rotate(head.quat, {1, 0, 0}), up = rotate(head.quat, {0, 1, 0}),
               p = g.motion.flying ? g.motion.position : held_point(hv, g.hand);
    if (g.awaiting_debit)
        return;
    vr_food_mesh::draw(scene, g.food, g.motion.flying ? g.throw_pose : hv, g.hand, p);
    // Keep the label beside the actual enlarged bounds, including long carrots.
    const auto& pose = g.motion.flying ? g.throw_pose : hv;
    const auto label = p + right * (vr_food_mesh::extent(g.food, pose, g.hand, right) + .025f) + up * .015f;
    vr_widgets::text(scene, label, right, up, .0013f, g.name.substr(0, 14), {1, .9f, .6f});
    vr_widgets::text(scene, label - up * .018f, right, up, .0022f, "x " + std::to_string(g.count), {.4f, 1, .65f});
}
const Feature kVrFeedingFeature = {
    .name = "vr_feeding", .install = &install, .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
