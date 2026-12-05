// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
namespace nxrt::games::pkp::vr_recenter {
struct Hold {
    uint64_t since = 0, epoch = 0, last = 0;
    bool fired = false;
    bool update(bool touching, uint64_t reference, uint64_t now) {
        if (!touching || reference != epoch || now <= last || now - last > 150000000ull) {
            since = 0;
            fired = false;
        }
        epoch = reference;
        last = now;
        if (!touching)
            return false;
        if (!since)
            since = now;
        if (!fired && now - since >= 1000000000ull) {
            fired = true;
            return true;
        }
        return false;
    }
    float progress(uint64_t now) const { return since && !fired && now >= since ? static_cast<float>(now - since) / 1e9f : 0.f; }
};
} // namespace nxrt::games::pkp::vr_recenter
