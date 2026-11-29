// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_grab.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp::vr_status {
void draw(xr::SpatialScene& scene, const spatial::RigidPose& watch, float radius);
}
