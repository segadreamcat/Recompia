// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_math.h"
#include "nxrt/xr.h"
#include <array>
#include <cstdint>
namespace nxrt::games::pkp::vr_rototiller {
// A rolling pair of hands or two arm circles, evaluated only while both tool hands are enabled.
class Gesture {
    struct Sample {
        uint64_t time = 0;
        spatial::Vec3 hand[2];
    };
    std::array<Sample, 96> samples{};
    unsigned count = 0;
    uint64_t until = 0, epoch = 0;

  public:
    bool update(uint64_t now, const xr::EyeView& head, const xr::HandView& left, const xr::HandView& right, bool allowed);
    void reset();
};
} // namespace nxrt::games::pkp::vr_rototiller
