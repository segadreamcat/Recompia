// SPDX-License-Identifier: GPL-3.0-or-later
#include "input/pkp_vr_rototiller.h"
#include <algorithm>
#include <cmath>
namespace nxrt::games::pkp::vr_rototiller {
namespace {
using namespace spatial;
bool circle(const std::array<Vec3, 96>& points, unsigned count) {
    if (count < 12)
        return false;
    Vec3 low = points[0], high = points[0], previous = points[0], previous_direction{}, turn{};
    float distance = 0, turning = 0;
    bool have_direction = false;
    for (unsigned i = 1; i < count; ++i) {
        const Vec3 p = points[i];
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        const Vec3 step = p - previous;
        const float size = length(step);
        // Ignore tracking jitter rather than counting every change of direction as a turn.
        if (size < .012f)
            continue;
        const Vec3 direction = step * (1 / size);
        if (have_direction) {
            const Vec3 axis = cross(previous_direction, direction);
            const float axis_size = length(axis), angle = std::atan2(axis_size, dot(previous_direction, direction));
            if (angle > 1.3f)
                return false; // abrupt reversals and discontinuities are not circular motion
            if (axis_size > 1e-5f)
                turn = turn + axis * (angle / axis_size);
            turning += angle;
        }
        distance += size;
        previous = p;
        previous_direction = direction;
        have_direction = true;
    }
    float spans[] = {high.x - low.x, high.y - low.y, high.z - low.z};
    std::sort(std::begin(spans), std::end(spans));
    if (spans[1] < .075f || distance < .28f || turning < 2.6f || length(turn) < turning * .72f)
        return false;
    const float radius = distance / turning;
    return radius >= .055f && radius <= .65f;
}
} // namespace
void Gesture::reset() {
    count = 0;
    until = 0;
}
bool Gesture::update(uint64_t now, const xr::EyeView& head, const xr::HandView& left, const xr::HandView& right, bool allowed) {
    if (!allowed || !head.valid || !left.grip.valid || !right.grip.valid || left.squeeze < .6f || right.squeeze < .6f ||
        left.grip.reference_epoch != head.reference_epoch || right.grip.reference_epoch != head.reference_epoch) {
        reset();
        return false;
    }
    if (epoch != head.reference_epoch) {
        reset();
        epoch = head.reference_epoch;
    }
    if (count && (now <= samples[count - 1].time || now - samples[count - 1].time > 150000000ull))
        reset();
    if (count && now - samples[count - 1].time < 10000000ull)
        return now < until;
    Sample sample{now, {spatial::vec(left.grip.pos) - spatial::vec(head.center), spatial::vec(right.grip.pos) - spatial::vec(head.center)}};
    bool moving = false;
    if (count) {
        const float dt = static_cast<float>(now - samples[count - 1].time) * 1e-9f;
        for (int h = 0; h < 2; ++h) {
            const auto step = sample.hand[h] - samples[count - 1].hand[h];
            if (spatial::length(step) > .35f) {
                reset();
                return false;
            }
            sample.hand[h] = samples[count - 1].hand[h] + step * (1 - std::exp(-dt / .035f));
            moving |= spatial::length(sample.hand[h] - samples[count - 1].hand[h]) > dt * .15f;
        }
    }
    while (count && (now - samples[0].time > 1000000000ull || count == samples.size())) {
        std::move(samples.begin() + 1, samples.begin() + count, samples.begin());
        --count;
    }
    samples[count++] = sample;
    if (moving && now - samples[0].time >= 350000000ull) {
        std::array<spatial::Vec3, 96> paths[3];
        for (unsigned i = 0; i < count; ++i) {
            paths[0][i] = samples[i].hand[0];
            paths[1][i] = samples[i].hand[1];
            paths[2][i] = (samples[i].hand[0] - samples[i].hand[1]) * .5f;
        }
        if (circle(paths[2], count) || (circle(paths[0], count) && circle(paths[1], count)))
            until = now + 250000000ull;
    }
    return now < until;
}
} // namespace nxrt::games::pkp::vr_rototiller
