// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
namespace nxrt::games::pkp::menu_draw {
using Observer = void (*)(uint64_t pane, const float matrix[16], uint32_t size, uint8_t anchor);
// Register during installation, before the native draw thread starts.
void observe(const char* name, Observer observer);
} // namespace nxrt::games::pkp::menu_draw
