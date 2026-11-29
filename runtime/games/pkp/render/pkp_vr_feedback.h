// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp {
extern const Feature kVrFeedbackFeature;
namespace vr_feedback {
void draw(xr::SpatialScene& scene);
void strike(const float world[3]);
} // namespace vr_feedback
} // namespace nxrt::games::pkp
