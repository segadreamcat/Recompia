// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp {
extern const Feature kVrPhotoFeature;
namespace vr_photo {
bool begin(int hand);
void end();
void capture();
bool active();
int holding_hand();
bool place(uint64_t view);
void draw(xr::SpatialScene& scene);
} // namespace vr_photo
} // namespace nxrt::games::pkp
