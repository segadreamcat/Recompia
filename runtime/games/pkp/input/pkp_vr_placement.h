// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp {
extern const Feature kVrPlacementFeature;
namespace vr_placement {
bool captured(int hand);
bool animating();
void merge_input(uint64_t& buttons, uint64_t& capture);
void draw(xr::SpatialScene& scene);
// Falling seeds outlive native input locks and the equipped-stack preview.
void draw_drop(xr::SpatialScene& scene);
} // namespace vr_placement
} // namespace nxrt::games::pkp
