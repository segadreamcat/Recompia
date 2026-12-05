// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
namespace nxrt::games::pkp {
extern const Feature kVrWateringFeature;
namespace vr_watering {
void merge_input(uint64_t& buttons, uint64_t& capture);
}
} // namespace nxrt::games::pkp
