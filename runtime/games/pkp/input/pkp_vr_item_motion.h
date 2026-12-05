// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/spatial_math.h"
#include <algorithm>
#include <array>
#include <cstdint>
namespace nxrt::games::pkp::vr_item_motion {
using spatial::Vec3;
// Fit the main hand stroke over fresh tracked samples. The controller handle,
// rather than the offset fruit centre, supplies linear motion through wrist rolls.
struct Stroke {
    struct Sample {
        Vec3 point;
        uint64_t time;
    };
    std::array<Sample, 20> samples{};
    size_t count = 0;
    uint64_t frame = 0;
    Vec3 fallback{};
    void clear() { *this = {}; }
    void record(Vec3 p, uint64_t id, uint64_t now) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
            clear();
            return;
        }
        if (id && id == frame)
            return;
        if (count && now <= samples[count - 1].time)
            return;
        frame = id;
        if (count) {
            const auto& last = samples[count - 1];
            const float dt = (now - last.time) * 1e-9f;
            if (dt < .004f)
                return;
            const Vec3 v = (p - last.point) * (1.f / dt);
            if (spatial::length(v) > 15.f) {
                clear();
                frame = id;
            } else
                fallback = v;
        }
        if (count == samples.size()) {
            std::move(samples.begin() + 1, samples.end(), samples.begin());
            --count;
        }
        samples[count++] = {p, now};
    }
    Vec3 release(uint64_t now) const {
        if (!count || now < samples[count - 1].time || now - samples[count - 1].time > 150000000ull)
            return {};
        size_t first = 0;
        while (first + 1 < count && now - samples[first].time > 180000000ull)
            ++first;
        const Vec3 stroke = samples[count - 1].point - samples[first].point;
        const bool directional = spatial::length(stroke) > .035f;
        Vec3 best = fallback;
        float score = -1;
        for (size_t a = first; a < count; ++a)
            for (size_t b = a + 1; b < count; ++b) {
                const auto ns = samples[b].time - samples[a].time;
                if (ns < 32000000ull || ns > 96000000ull)
                    continue;
                const Vec3 v = (samples[b].point - samples[a].point) * (1e9f / static_cast<float>(ns));
                if (directional && spatial::dot(v, stroke) <= 0)
                    continue;
                const float age = static_cast<float>(now - samples[b].time) * 1e-9f;
                const float value = spatial::dot(v, v) * std::max(.1f, 1.f - age / .25f);
                if (value > score) {
                    score = value;
                    best = v;
                }
            }
        const float speed = spatial::length(best);
        return speed > 3.f ? best * (3.f / speed) : best;
    }
};
// Visual possession of one native equipped unit. Inventory is never copied or debited here.
struct Motion {
    int hand = 1;
    bool flying = false, armed = false, grip[2] = {};
    uint64_t last = 0, released = 0, epoch = 0;
    Vec3 position{}, previous{}, velocity{};
    Stroke stroke;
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
    int update(Vec3 palms[2], const bool valid[2], const bool squeeze[2], uint64_t e, uint64_t now, uint64_t sample = 0,
               const Vec3* handles = nullptr) {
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
                stroke.clear();
            } else {
                position = palms[hand];
                stroke.record(handles ? handles[hand] : palms[hand], sample, now);
                const int other = 1 - hand;
                if (valid[other] && squeeze[other] && !grip[other] && spatial::length(palms[other] - position) < .17f) {
                    hand = other;
                    position = palms[hand];
                    velocity = {};
                    stroke.clear();
                    armed = false;
                    received = hand;
                } else {
                    if (squeeze[hand] && !grip[hand])
                        armed = true;
                    if (armed && !squeeze[hand] && grip[hand]) {
                        flying = true;
                        armed = false;
                        released = now;
                        velocity = stroke.release(now);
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
