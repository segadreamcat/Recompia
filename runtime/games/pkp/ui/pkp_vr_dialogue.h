// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp {
extern const Feature kVrDialogueFeature;
namespace vr_dialogue {
bool active();
bool draw(xr::SpatialScene& scene, const float hud[4]);
void merge_input(uint64_t& buttons, uint64_t& capture);
} // namespace vr_dialogue
} // namespace nxrt::games::pkp
