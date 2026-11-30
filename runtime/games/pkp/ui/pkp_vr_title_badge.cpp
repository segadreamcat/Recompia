// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/pkp_vr_title_badge.h"
#include "ui/pkp_bitmap_font.h"
#include <algorithm>
#include <cmath>
namespace nxrt::games::pkp::vr_title_badge {
const std::vector<uint8_t>& pixels() {
    static const auto data = [] {
        std::vector<uint8_t> rgba(width * height * 4);
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < width; ++x) {
                float dx = std::max(std::fabs(x - (width - 1) * .5f) - (width * .5f - 12), 0.f),
                      dy = std::max(std::fabs(y - (height - 1) * .5f) - (height * .5f - 12), 0.f);
                const float d = std::sqrt(dx * dx + dy * dy);
                auto* p = &rgba[(y * width + x) * 4];
                if (d < 12) {
                    const bool edge = d > 8 || x < 4 || y < 4 || x >= width - 4 || y >= height - 4;
                    p[0] = edge ? 255 : 27;
                    p[1] = edge ? 255 : 95;
                    p[2] = edge ? 255 : 168;
                    p[3] = static_cast<uint8_t>(255 * std::clamp(12 - d, 0.f, 1.f));
                }
            }
        int left = 43;
        for (char c : {'V', 'R'}) {
            const auto g = bitmap_font::glyph(c);
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 5; ++col)
                    if ((g >> ((6 - row) * 5)) & (16u >> col))
                        for (int y = 0; y < 6; ++y)
                            for (int x = 0; x < 6; ++x) {
                                auto* p = &rgba[((11 + row * 6 + y) * width + left + col * 6 + x) * 4];
                                p[0] = 255;
                                p[1] = 222;
                                p[2] = 39;
                                p[3] = 255;
                            }
            left += 36;
        }
        return rgba;
    }();
    return data;
}
} // namespace nxrt::games::pkp::vr_title_badge
