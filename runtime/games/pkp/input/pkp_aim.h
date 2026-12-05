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
// Recent local native placement cell, including the ordinary A-button preview.
bool placement_target(float target[3]);
bool vr_target(float target[3], const float *eye = nullptr, const float *direction = nullptr);
// First solid terrain face crossed by a finite world-space segment, independent of tool reach.
bool trace_segment(const float from[3], const float to[3], float hit[3], float normal[3]);
}

}  // namespace nxrt::games::pkp
