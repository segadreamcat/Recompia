// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <cstdint>
namespace nxrt::games::pkp::vr_headbutt {
// A small pull-back followed by a forward lean or nod. Samples are tracking-space
// positions, so native joystick movement cannot supply the gesture's impulse.
class Gesture {
    uint64_t last_ = 0, started_ = 0, cooldown_ = 0, epoch_ = 0, context_ = 0;
    float x_ = 0, z_ = 0, fx_ = 0, fz_ = -1, pitch_ = 0, back_ = 0, up_ = 0, previous_ = 0, previous_pitch_ = 0;
    bool initialized_ = false, armed_ = false;

  public:
    void reset() {
        initialized_ = armed_ = false;
        last_ = started_ = 0;
    }
    bool update(bool valid, uint64_t context, uint64_t epoch, float x, float z, float fx, float fz, float pitch, uint64_t now) {
        const float length = std::hypot(fx, fz);
        if (!valid || !context || !std::isfinite(x) || !std::isfinite(z) || !std::isfinite(pitch) || !std::isfinite(length) ||
            length < .25f) {
            reset();
            return false;
        }
        if (epoch != epoch_ || context != context_ || (last_ && (now <= last_ || now - last_ > 250000000ull)))
            reset();
        epoch_ = epoch;
        context_ = context;
        fx /= length;
        fz /= length;
        if (!initialized_) {
            initialized_ = true;
            x_ = x;
            z_ = z;
            fx_ = fx;
            fz_ = fz;
            pitch_ = pitch;
            previous_ = previous_pitch_ = back_ = up_ = 0;
            last_ = now;
            return false;
        }
        const float dt = static_cast<float>(now - last_) * 1e-9f;
        last_ = now;
        if (dt <= 0 || now < cooldown_) {
            reset();
            return false;
        }
        if (fx * fx_ + fz * fz_ < .8f) {
            reset();
            return false;
        }
        const float forward = (x - x_) * fx_ + (z - z_) * fz_, tilt = pitch - pitch_;
        const float speed = (forward - previous_) / dt, angular = (tilt - previous_pitch_) / dt;
        previous_ = forward;
        previous_pitch_ = tilt;
        back_ = std::fmin(back_, forward);
        up_ = std::fmax(up_, tilt);
        if (!armed_ && (back_ < -.035f || up_ > .16f)) {
            armed_ = true;
            started_ = now;
        }
        if (armed_) {
            const bool lean = back_ < -.035f && forward - back_ > .065f && forward > -.015f && speed > .22f;
            const bool nod = up_ > .16f && up_ - tilt > .24f && tilt < .03f && angular < -.8f;
            if (now - started_ > 1200000000ull || forward < -.30f || std::fabs(tilt) > 1.f) {
                reset();
                return false;
            }
            if (lean || nod) {
                cooldown_ = now + 1500000000ull;
                reset();
                return true;
            }
        } else if (std::fabs(forward) > .025f || std::fabs(tilt) > .12f) {
            // An ordinary forward lean or head look cannot build up stale arming.
            if (forward > .025f || tilt < -.12f)
                reset();
        }
        return false;
    }
};
} // namespace nxrt::games::pkp::vr_headbutt
