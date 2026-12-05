// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp {
extern const Feature kVrCraftingFeature;
namespace vr_crafting {
bool active();
bool captured(int hand);
bool draw(xr::SpatialScene &scene);
void merge_input(uint64_t &buttons, uint64_t &capture);
} // namespace vr_crafting
} // namespace nxrt::games::pkp
