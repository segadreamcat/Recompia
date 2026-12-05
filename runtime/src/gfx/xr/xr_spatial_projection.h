// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_math.h"
#include "nxrt/xr.h"
#include <array>
namespace nxrt::xr::detail {
inline std::array<float, 16> spatial_projection(const Tag& tag) {
    using namespace spatial;
    const float* f = tag.fov_ok ? tag.fov : nullptr;
    const float left = f ? f[0] : tag.view.tan_left, right = f ? f[1] : tag.view.tan_right, up = f ? f[2] : tag.view.tan_up,
                down = f ? f[3] : tag.view.tan_down;
    const float q[] = {-tag.view.quat[0], -tag.view.quat[1], -tag.view.quat[2], tag.view.quat[3]};
    const Vec3 columns[] = {rotate(q, {1, 0, 0}), rotate(q, {0, 1, 0}), rotate(q, {0, 0, 1}), rotate(q, vec(tag.view.pos) * -1.f)};
    std::array<float, 16> out{};
    for (int i = 0; i < 4; ++i) {
        const auto& a = columns[i];
        out[i * 4] = (2 * a.x + (right + left) * a.z) / (right - left);
        out[i * 4 + 1] = (-2 * a.y - (up + down) * a.z) / (up - down);
        out[i * 4 + 2] = -a.z - (i == 3 ? .02f : 0.f);
        out[i * 4 + 3] = -a.z;
    }
    return out;
}
} // namespace nxrt::xr::detail
