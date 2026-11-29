// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_grab.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp::vr_menu {
bool active();
void set_active(bool value);
void tap(float u, float v);
void draw(xr::SpatialScene& scene, const spatial::RigidPose& surface, float width, float height);
} // namespace nxrt::games::pkp::vr_menu
