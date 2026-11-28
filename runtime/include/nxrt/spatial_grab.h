// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_math.h"
namespace nxrt::spatial {
struct RigidPose {
    Vec3 origin{}, right{1, 0, 0}, up{0, 1, 0}, normal{0, 0, 1};
    Vec3 local(Vec3 point) const {
        const Vec3 d = point - origin;
        return {dot(d, right), dot(d, up), dot(d, normal)};
    }
};
// A released object stays in reference space. Regrabbing records a grip-relative
// offset so moving it never snaps it to the centre or orientation of the hand.
class Grabbable {
    RigidPose world_, relative_;
    int hand_ = -1;
    bool valid_ = false;

  public:
    void hold(int hand, Vec3 grip, const float quat[4], const RigidPose& pose) {
        const float inverse[] = {-quat[0], -quat[1], -quat[2], quat[3]};
        relative_ = {rotate(inverse, pose.origin - grip), rotate(inverse, pose.right), rotate(inverse, pose.up),
                     rotate(inverse, pose.normal)};
        world_ = pose;
        hand_ = hand;
        valid_ = true;
    }
    void follow(Vec3 grip, const float quat[4]) {
        if (hand_ < 0)
            return;
        world_ = {grip + rotate(quat, relative_.origin), rotate(quat, relative_.right), rotate(quat, relative_.up),
                  rotate(quat, relative_.normal)};
    }
    void release() { hand_ = -1; }
    void clear() {
        hand_ = -1;
        valid_ = false;
    }
    int hand() const { return hand_; }
    bool valid() const { return valid_; }
    const RigidPose& pose() const { return world_; }
};
} // namespace nxrt::spatial
