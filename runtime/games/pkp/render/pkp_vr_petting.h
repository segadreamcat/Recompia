// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp {
extern const Feature kVrPettingFeature;
namespace vr_petting {
void draw(xr::SpatialScene& scene);
}
} // namespace nxrt::games::pkp
