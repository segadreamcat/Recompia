// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/xr.h"
namespace nxrt::games::pkp::vr_hud_sheet {
void draw(xr::SpatialScene &scene, const xr::EyeView &head, uint64_t now,
          const float *hud, const float *hole);
void reset();
} // namespace nxrt::games::pkp::vr_hud_sheet
