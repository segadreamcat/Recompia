// SPDX-License-Identifier: GPL-3.0-or-later
// Camera aim (pkp_aim.cpp): ability and tool targets are aimed where the camera looks, not where the character faces. [pkp] camera_aim,
// on by default.
#pragma once
#include "core/pkp_feature.h"

namespace nxrt::games::pkp {

extern const Feature kAimFeature;
namespace aim {
// Freeze a VR gesture's ray until the native action takes ownership; returns the solid block centre.
bool begin_vr_strike(uint64_t now_ns, float target[3], const float *eye = nullptr, const float *direction = nullptr);
// Probe the same native target without committing an attack.
void held_ray(uint64_t now_ns, const float eye[3], const float direction[3]);
bool vr_place_target(float target[3], const float eye[3], const float direction[3]);
bool vr_target(float target[3], const float *eye = nullptr, const float *direction = nullptr);
}

}  // namespace nxrt::games::pkp
