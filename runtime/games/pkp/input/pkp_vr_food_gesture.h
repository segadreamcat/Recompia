// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <cstdint>
namespace nxrt::games::pkp::vr_feeding {
// One bite per deliberate approach. Invalid tracking and menus require a fresh
// withdrawal; a hand already beside the face never arms itself on selection.
class MouthGesture {
    bool armed_ = false;
    uint64_t near_since_ = 0, last_ = 0;

  public:
    void reset() {
        armed_ = false;
        near_since_ = last_ = 0;
    }
    bool update(bool valid, float distance, uint64_t now) {
        if (!valid || !std::isfinite(distance) || (last_ && (now < last_ || now - last_ > 250000000ull))) {
            reset();
            if (!valid || !std::isfinite(distance))
                return false;
        }
        last_ = now;
        if (distance > .28f) {
            armed_ = true;
            near_since_ = 0;
        } else if (distance < .14f && armed_) {
            if (!near_since_)
                near_since_ = now;
            if (now - near_since_ >= 350000000ull) {
                armed_ = false;
                near_since_ = 0;
                return true;
            }
        } else
            near_since_ = 0;
        return false;
    }
};
} // namespace nxrt::games::pkp::vr_feeding
