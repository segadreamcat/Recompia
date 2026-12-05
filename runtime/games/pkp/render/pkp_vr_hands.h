// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
namespace nxrt::games::pkp {
extern const Feature kVrHandsFeature;
namespace vr_hands {
bool tool_active(int hand);
bool tool_visible(int hand);
}
} // namespace nxrt::games::pkp
