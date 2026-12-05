// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/pkp_held_item.h"
#include "nxrt/qpc.h"
namespace nxrt::games::pkp::held_item {
uint64_t player(uint64_t base) { return guest::deref(guest::deref(base + layout::kPlayerManager) + layout::kManagerPlayer); }
uint64_t local(::Ctx* c, uint64_t base, uint64_t actor) {
    const uint64_t fn = guest::deref(guest::deref(actor) + layout::kLocalPlayerVslot);
    return guest::ok(fn, 4) ? guest::call(c, fn, actor) : 0;
}
uint64_t slot(::Ctx* c, uint64_t base, uint64_t owner, int index) {
    return owner && index >= 0 && index < 120 ? guest::call(c, base + layout::kFeedSlot, owner, index) : 0;
}
bool selected(::Ctx* c, uint64_t base, int cached, Stack& out) {
    int index = -1;
    uint64_t value = 0;
    out = {};
    const uint64_t owner = local(c, base, player(base)), save = guest::deref(base + layout::kSaveRoot);
    if (!guest::ok(owner + layout::kLocalItemEquipped, 1) || !guest::rd<uint8_t>(owner + layout::kLocalItemEquipped) ||
        !guest::ok(owner + layout::kLocalInventoryMode, 1) || !save)
        return false;
    const uint64_t held =
        guest::call(c, base + layout::kEquippedSlot, save + layout::kSaveCommon, guest::rd<uint8_t>(owner + layout::kLocalInventoryMode));
    if (!guest::ok(held, 16))
        return false;
    // Only resolve the stack on a change, not 120 calls per frame.
    if (cached >= 0 && slot(c, base, owner, cached) == held)
        index = cached;
    else {
        index = -1;
        for (int i = 0; i < 120; ++i)
            if (slot(c, base, owner, i) == held) {
                index = i;
                break;
            }
    }
    if (index < 0)
        return false;
    value = guest::rd<uint64_t>(held + 8);
    out = {held, value, index, items::id_of(value), items::count_of(value)};
    return out.id && out.count;
}
namespace {
int pending = -1;
uint64_t until = 0;
} // namespace
void bag_pick(int hand) {
    if (hand >= 0 && hand < 2) {
        pending = hand;
        until = qpc::now_ns() + 5000000000ull;
    }
}
int picked_hand(uint64_t now) {
    const int hand = now < until ? pending : -1;
    pending = -1;
    until = 0;
    return hand;
}
} // namespace nxrt::games::pkp::held_item
