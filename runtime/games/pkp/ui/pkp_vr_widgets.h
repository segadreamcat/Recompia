// SPDX-License-Identifier: GPL-3.0-or-later
// Compact reference-space labels, shared by the held menu and wrist feedback.
#pragma once
#include "nxrt/spatial_mesh.h"
#include "ui/pkp_bitmap_font.h"
#include <cctype>
#include <string_view>
namespace nxrt::games::pkp::vr_widgets {
using bitmap_font::glyph;
inline void text(xr::SpatialScene& scene, spatial::Vec3 top_left, spatial::Vec3 right, spatial::Vec3 up, float pixel,
                 std::string_view label, spatial::Vec3 color = {.9f, .95f, 1}) {
    spatial::MeshWriter w(scene);
    for (char c : label) {
        const uint64_t g = glyph(c);
        for (int row = 0; row < 7; ++row) {
            const unsigned mask = static_cast<unsigned>((g >> ((6 - row) * 5)) & 31);
            for (int col = 0; col < 5;) {
                if (!(mask & (16u >> col))) {
                    ++col;
                    continue;
                }
                const int start = col++;
                while (col < 5 && (mask & (16u >> col)))
                    ++col;
                w.quad(top_left + right * ((start + col) * .5f * pixel) - up * ((row + .5f) * pixel), right, up, (col - start) * pixel,
                       pixel, color);
            }
        }
        top_left = top_left + right * (6 * pixel);
    }
}
} // namespace nxrt::games::pkp::vr_widgets
