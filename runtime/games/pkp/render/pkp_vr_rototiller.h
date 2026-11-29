// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_math.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp::vr_rototiller {
void draw(xr::SpatialScene& scene, spatial::Vec3 origin, spatial::Vec3 side, spatial::Vec3 fingers, spatial::Vec3 palm, int hand,
          float grow, float curl = 0);
}
