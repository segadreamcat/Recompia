// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_math.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp::vr_strength {
bool available(uint8_t skill);
void reset();
void draw(xr::SpatialScene &scene, spatial::Vec3 origin, spatial::Vec3 side,
          spatial::Vec3 fingers, spatial::Vec3 palm, int hand, float grow,
          float curl);
void merge_input(uint64_t &buttons, uint64_t &capture, unsigned hands);
} // namespace nxrt::games::pkp::vr_strength
