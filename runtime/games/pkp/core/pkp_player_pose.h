// SPDX-License-Identifier: GPL-3.0-or-later
// Synchronise the local player's heading with its native movement controller and save-backed pose.
#pragma once
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include <cmath>
namespace nxrt::games::pkp::player_pose {
inline void face(uint64_t base, uint64_t character, float heading) {
    if (!std::isfinite(heading) || !guest::ok(character, layout::kPlayerModeByte + 1))
        return;
    guest::wr<float>(character + layout::kHeading, heading);
    constexpr uint64_t kMoveTable = 0x356a778, kControllerYaw = 0x64;
    const uint64_t moves = guest::deref(base + kMoveTable), move = guest::deref(moves + 0x58);
    if (guest::ok(move + layout::kController + kControllerYaw, sizeof(float)))
        guest::wr<float>(move + layout::kController + kControllerYaw, heading);
    if (!guest::rd<uint32_t>(character + layout::kPlayerMode) && !guest::rd<uint8_t>(character + layout::kPlayerModeByte)) {
        const uint64_t save = guest::deref(base + layout::kSaveRoot);
        if (guest::ok(save + layout::kSaveHeading, sizeof(float)))
            guest::wr<float>(save + layout::kSaveHeading, heading);
    }
}
} // namespace nxrt::games::pkp::player_pose
