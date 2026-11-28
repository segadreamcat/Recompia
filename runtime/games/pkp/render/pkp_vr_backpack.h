// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "input/pkp_vr_inventory.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp::vr_backpack {
void draw(xr::SpatialScene& scene, const vr_inventory::Panel& panel);
}
