// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
namespace nxrt::games::pkp {
extern const Feature kVrAvatarFeature;
namespace vr_avatar {
void update(::Ctx *c, bool hide);
// The actual native Surf form, independent of which move is selected. Optional heading uses the player's native position mode.
bool swimming(float *heading = nullptr);
} // namespace vr_avatar
} // namespace nxrt::games::pkp
