// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp {
extern const Feature kVrPhotoFeature;
namespace vr_photo {
bool begin(int hand);
void end(bool force = false);
bool active();
int holding_hand();
bool view(xr::EyeView& eye);
bool taking_photo();
void readback_recorded(uint32_t width, uint32_t height);
void draw(xr::SpatialScene& scene);
void merge_input(uint64_t& buttons, uint64_t& capture);
} // namespace vr_photo
} // namespace nxrt::games::pkp
