// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
namespace nxrt::games::pkp {
extern const Feature kVrActionContextFeature;
namespace vr_action_context {
uint64_t button(uint8_t text);
uint64_t context(uint8_t text);
} // namespace vr_action_context
} // namespace nxrt::games::pkp
