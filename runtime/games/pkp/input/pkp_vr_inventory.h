// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
namespace nxrt::games::pkp {
extern const Feature kVrInventoryFeature;
namespace vr_inventory {
struct Panel {
    bool active = false, camera_hover = false, item_hover = false;
    int hand = 0;
    float bag_center[3] = {}, open = 0;
    float center[3] = {}, right[3] = {}, up[3] = {0, 1, 0};
    float width = 1.08f, height = .6075f;
    bool pointing = false, hovered = false;
    float pointer_from[3] = {}, pointer_to[3] = {};
    float hover[4] = {}; // normalized native canvas rectangle
};
// Grip ownership persists until release, including after the hand leaves the
// back reach zone.
bool captured(int hand);
bool busy();
void fingertip(int hand, const float point[3], bool valid);
bool hide_models();
Panel panel();
void merge_input(uint64_t& buttons, uint64_t& capture);
} // namespace vr_inventory
} // namespace nxrt::games::pkp
