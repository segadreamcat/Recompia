// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "nxrt/config.h"
#include <algorithm>
namespace nxrt::games::pkp {
inline float vr_value(const char* key, double fallback, double lo, double hi) {
    return static_cast<float>(std::clamp(nxrt::config_get_double("vr", key, fallback), lo, hi));
}
} // namespace nxrt::games::pkp
