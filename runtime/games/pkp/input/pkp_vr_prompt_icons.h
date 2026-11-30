// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "input/pkp_prompt_icons.h"
#include <string_view>
namespace nxrt::games::pkp::vr_prompt_icons {
// Controller glyph names use @quest: so they never depend on the user's icon pack.
std::string icon(int slot, bool bag_reach);
std::string label(int slot, bool bag_reach);
prompt_icons::Image make(std::string_view name);
} // namespace nxrt::games::pkp::vr_prompt_icons
