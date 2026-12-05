// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
namespace nxrt::games::pkp::menu_touch {
// Deliberate touch on the native 1920x1080 UI canvas. Selection is confirmed
// before sending A. With confirm false the cursor only moves to the entry (no A,
// and a tapped footer never sends A), for screens where A commits something.
bool request(float x, float y, uint64_t expected = 0, bool confirm = true);
void set_active(bool active);
void set_dialogue_active(bool active);
void set_bag_active(bool active);
void set_crafting_active(bool active);
struct Target {
    float x0, y0, x1, y1;
    uint64_t identity;
};
size_t targets(Target* out, size_t capacity);
// Main UI thread only. Controller threads enqueue taps and read the virtual pad atomically.
void frame();
uint64_t buttons();
void cancel();
bool phone_home();
} // namespace nxrt::games::pkp::menu_touch
