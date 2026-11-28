// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
namespace nxrt::games::pkp::menu_touch {
// Deliberate touch on the native 1920x1080 UI canvas. Selection is confirmed
// before sending A.
bool request(float x, float y);
void set_active(bool active);
// Main UI thread only. Controller threads enqueue taps and read the virtual pad atomically.
void frame();
uint64_t buttons();
void cancel();
bool phone_home();
} // namespace nxrt::games::pkp::menu_touch
