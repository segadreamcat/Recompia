// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_math.h"
#include "nxrt/xr.h"
#include <cstdint>
namespace nxrt::games::pkp::vr_food_mesh {
void prepare(uint32_t item);
float extent(uint32_t item, const xr::HandView& hand, int side, spatial::Vec3 axis);
spatial::Vec3 held_point(uint32_t item, const xr::HandView& hand, int side);
void draw(xr::SpatialScene& scene, uint32_t item, const xr::HandView& hand, int side, spatial::Vec3 center, bool bitten = false);
void splat(xr::SpatialScene& scene, uint32_t item, spatial::Vec3 center, spatial::Vec3 normal, float seconds);
} // namespace nxrt::games::pkp::vr_food_mesh
