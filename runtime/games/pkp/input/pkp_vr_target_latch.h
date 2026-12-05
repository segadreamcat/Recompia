// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <cstdint>
namespace nxrt::games::pkp::vr_feedback {
struct TargetLatch {
    uint64_t since = 0, last = 0, lost = 0;
    float cell[3] = {};
    bool ready = false;
    bool update(bool active, const float point[3], uint64_t now) {
        if (!active) {
            if (!lost)
                lost = now;
            if (now - lost > 200000000ull) {
                ready = false;
                since = 0;
            }
            return false;
        }
        lost = 0;
        const bool changed = std::fabs(point[0] - cell[0]) + std::fabs(point[1] - cell[1]) + std::fabs(point[2] - cell[2]) > 1.f;
        if (changed) {
            for (int i = 0; i < 3; ++i)
                cell[i] = point[i];
            since = now;
            ready = false;
        }
        if (!since)
            since = now;
        if (!ready && now - since >= 80000000ull && (!last || now - last >= 300000000ull)) {
            ready = true;
            last = now;
            return true;
        }
        return false;
    }
};
} // namespace nxrt::games::pkp::vr_feedback
