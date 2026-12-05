// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
namespace nxrt {
struct RectRegion {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
// Disjoint pieces of a rectangular surface after removing rectangular holes.
// Overflow fails closed by dropping the affected piece, never covering a hole.
template <size_t N = 64> struct RectPieces {
    std::array<RectRegion, N> values{};
    size_t count = 0;
    explicit RectPieces(RectRegion r) { values[count++] = r; }
    void subtract(RectRegion hole) {
        const auto before = *this;
        count = 0;
        auto add = [&](RectRegion r) {
            if (r.x1 > r.x0 && r.y1 > r.y0 && count < N)
                values[count++] = r;
        };
        for (size_t i = 0; i < before.count; ++i) {
            const auto r = before.values[i];
            const float x0 = std::max(r.x0, hole.x0), y0 = std::max(r.y0, hole.y0), x1 = std::min(r.x1, hole.x1),
                        y1 = std::min(r.y1, hole.y1);
            if (x1 <= x0 || y1 <= y0) {
                add(r);
                continue;
            }
            add({r.x0, r.y0, r.x1, y0});
            add({r.x0, y1, r.x1, r.y1});
            add({r.x0, y0, x0, y1});
            add({x1, y0, r.x1, y1});
        }
    }
};
} // namespace nxrt
