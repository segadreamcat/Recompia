// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
namespace nxrt::games::pkp::vr_locomotion {
void install(const FeatureInstall& in);
void remove();
// Physical yaw already applied to the native follow camera; remove it from the
// rendering basis so the tracked pose contributes that rotation exactly once.
float applied_yaw();
// Stable first-person yaw from the native follow heading, before camera collision offsets.
bool follow_yaw(uint64_t base, float& radians);
} // namespace nxrt::games::pkp::vr_locomotion
