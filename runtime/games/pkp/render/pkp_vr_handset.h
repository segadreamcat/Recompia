// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp {
extern const Feature kVrHandsetFeature;
namespace vr_handset {
bool active();
bool busy();
// Relinquish only the physical menu surface; native Photo Mode is already open.
void stow_for_photo();
int holding_hand();
void holding_offset(float out[3]);
bool captured(int hand);
// Exact fingertip from the same hand model that is rendered; no independent
// approximation of the controller offset.
void fingertip(int hand, const float point[3], bool valid);
void draw(xr::SpatialScene& scene);
void merge_input(uint64_t& buttons, uint64_t& capture);
} // namespace vr_handset
} // namespace nxrt::games::pkp
