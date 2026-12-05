// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp {
extern const Feature kVrFeedingFeature;
namespace vr_feeding {
void bag_pick(int hand);
bool captured(int hand);
void merge_input(uint64_t& buttons, uint64_t& capture);
void draw(xr::SpatialScene& scene, const xr::HandView& left, const xr::HandView& right);
} // namespace vr_feeding
} // namespace nxrt::games::pkp
