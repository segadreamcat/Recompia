// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core/pkp_feature.h"
namespace nxrt::games::pkp {
extern const Feature kVrBreathFeature;
namespace vr_breath {
struct Status {
    const char* label;
    float level;
    bool speech, held;
};
Status status();
uint64_t buttons();
}
} // namespace nxrt::games::pkp
