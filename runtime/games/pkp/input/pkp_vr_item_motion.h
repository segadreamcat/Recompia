// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_math.h"
#include <algorithm>
#include <cstdint>
namespace nxrt::games::pkp::vr_item_motion {
using spatial::Vec3;
// Visual possession of one native equipped unit. Inventory is never copied or debited here.
struct Motion {
    int hand = 1;
    bool flying = false, armed = false, grip[2] = {};
    uint64_t last = 0, released = 0, epoch = 0;
    Vec3 position{}, previous{}, velocity{};
    void reset(int h, Vec3 p, uint64_t e, uint64_t now, bool left = false, bool right = false) {
        *this = {};
        hand = h;
        position = previous = p;
        epoch = e;
        last = now;
        grip[0] = left;
        grip[1] = right;
    }
    // Return the receiving hand on a pass/catch, -1 otherwise.
    int update(Vec3 palms[2], const bool valid[2], const bool squeeze[2], uint64_t e, uint64_t now) {
        if (e != epoch || now <= last || now - last > 150000000ull) {
            reset(hand, valid[hand] ? palms[hand] : position, e, now, squeeze[0], squeeze[1]);
            return -1;
        }
        const float dt = static_cast<float>(now - last) * 1e-9f;
        last = now;
        int received = -1;
        if (!flying) {
            if (!valid[hand]) {
                armed = false;
                velocity = {};
            } else {
                position = palms[hand];
                const auto sample = (position - previous) * (1.f / dt);
                // Reject tracking jumps instead of turning them into a throw.
                velocity = spatial::length(sample) < 7.f ? velocity * .45f + sample * .55f : Vec3{};
                const int other = 1 - hand;
                if (valid[other] && squeeze[other] && !grip[other] && spatial::length(palms[other] - position) < .17f) {
                    hand = other;
                    position = palms[hand];
                    velocity = {};
                    armed = false;
                    received = hand;
                } else {
                    if (squeeze[hand] && !grip[hand])
                        armed = true;
                    if (armed && !squeeze[hand] && grip[hand]) {
                        flying = true;
                        armed = false;
                        released = now;
                        const float speed = spatial::length(velocity);
                        if (speed > 3.f)
                            velocity = velocity * (3.f / speed);
                    }
                }
            }
        } else {
            velocity.y -= 3.5f * dt;
            position = position + velocity * dt;
            for (int h = 0; h < 2; ++h) {
                if (!valid[h] || !squeeze[h] || now - released < (h == hand ? 350000000ull : 100000000ull))
                    continue;
                // Swept catch: a low-frame-rate fruit cannot step through a palm.
                const Vec3 segment = position - previous;
                const float den = spatial::dot(segment, segment);
                const float t = den > 1e-8f ? std::clamp(spatial::dot(palms[h] - previous, segment) / den, 0.f, 1.f) : 0.f;
                if (spatial::length(previous + segment * t - palms[h]) < .17f) {
                    hand = h;
                    position = palms[h];
                    velocity = {};
                    flying = false;
                    received = h;
                    break;
                }
            }
            // A lost prop returns to its equipped hand; it never becomes a second world item.
            if (flying && (now - released > 4000000000ull || spatial::length(position - palms[hand]) > 4.f)) {
                flying = false;
                position = palms[hand];
                velocity = {};
                armed = false;
            }
        }
        previous = position;
        grip[0] = squeeze[0];
        grip[1] = squeeze[1];
        return received;
    }
};
} // namespace nxrt::games::pkp::vr_item_motion
