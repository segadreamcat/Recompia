// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_items.h"
namespace nxrt::games::pkp::held_item {
struct Stack {
    uint64_t address = 0, payload = 0;
    int index = -1;
    uint32_t id = 0, count = 0;
};
uint64_t player(uint64_t base);
uint64_t local(::Ctx* c, uint64_t base, uint64_t actor);
uint64_t slot(::Ctx* c, uint64_t base, uint64_t owner, int index);
bool selected(::Ctx* c, uint64_t base, int cached, Stack& out);
// A take-out intent is consumed only after the native inventory commits it.
void bag_pick(int hand);
int picked_hand(uint64_t now);
} // namespace nxrt::games::pkp::held_item
