// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_grab.h"
#include "nxrt/xr.h"
namespace nxrt::games::pkp::vr_device_pose {
enum class Device { Bag, Pokedex, Camera };
bool available(Device device, int hand);
spatial::RigidPose initial(Device device, int hand, spatial::Vec3 grip, const float quat[4], const spatial::RigidPose& fallback);
void arm(Device device);
void cancel();
void prepare(Device device, spatial::Grabbable& object);
bool can_grab(Device device);
void grabbed(Device device, int hand, const spatial::Grabbable& object);
bool reset(Device device);
} // namespace nxrt::games::pkp::vr_device_pose
