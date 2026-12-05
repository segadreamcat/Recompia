// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/xr.h"
#include <array>
namespace nxrt::games::pkp::vr_world_labels {
struct Regions {
    uint32_t count = 0;
    std::array<std::array<float, 4>, 8> rects{};
};
void install();
Regions snapshot();
void draw(xr::SpatialScene& scene, const xr::EyeView& head, const Regions& regions);
} // namespace nxrt::games::pkp::vr_world_labels
