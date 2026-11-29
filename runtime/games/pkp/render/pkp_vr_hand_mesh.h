// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_math.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp::vr_hand_mesh {
using V = spatial::Vec3;
struct Frame {
    bool valid = false;
    int side = 0;
    V origin;
    float quat[4] = {0, 0, 0, 1};
    float index_curl = 0, fingers_curl = 0;
    bool animated = false;
    float size = .19f, roll_c = 1, roll_s = 0, pitch_c = 1, pitch_s = 0;
};
void animate(uint64_t now, const xr::HandView& left, const xr::HandView& right);
Frame frame(const xr::HandView& hand, int side);
V direction(const Frame& f, V point);
V point(const Frame& f, V point);
V index_tip(const Frame& f, float trigger);
void glove(xr::SpatialScene& scene, const Frame& f, const xr::HandView& hand, float squash = 1);
} // namespace nxrt::games::pkp::vr_hand_mesh
