// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/pkp_vr_status.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_breath.h"
#include "ui/pkp_vr_widgets.h"
#include <algorithm>
#include <cstring>
namespace nxrt::games::pkp::vr_status {
void draw(xr::SpatialScene& scene, const spatial::RigidPose& w, float radius) {
    using V = spatial::Vec3;
    if (settings::get_bool(settings::Key::VrMicStatus)) {
        const auto mic = vr_breath::status();
        const V center = w.origin - w.up * (radius + .012f) + w.normal * .001f;
        spatial::MeshWriter writer(scene);
        const V color = mic.held ? V{.2f, 1, .4f} : mic.speech ? V{1, .55f, .08f} : V{.2f, .7f, 1};
        writer.quad(center, w.right, w.up, .052f, .022f, {.015f, .02f, .03f});
        const char* label = mic.held                                       ? "INHALE"
                            : mic.speech                                   ? "SPEECH"
                            : !std::strcmp(mic.label, "MIC NOT CONNECTED") ? "NO MIC"
                            : !std::strcmp(mic.label, "MIC PAUSED - MENU") ? "PAUSED"
                            : !std::strcmp(mic.label, "MIC CALIBRATING")   ? "CALIB"
                            : !std::strcmp(mic.label, "NO MIC AUDIO")      ? "NO AUDIO"
                            : !std::strcmp(mic.label, "MIC OFF")           ? "OFF"
                            : !std::strcmp(mic.label, "MIC READY")         ? "READY"
                                                                           : "QUIET";
        vr_widgets::text(scene, center - w.right * .022f + w.up * .008f + w.normal * .001f, w.right, w.up, .0013f, label, color);
        writer.quad(center - w.up * .006f + w.normal * .001f - w.right * (.02f * (1 - mic.level * .5f)), w.right, w.up,
                    .04f * std::max(.02f, mic.level * .5f), .003f, color);
    }
}
} // namespace nxrt::games::pkp::vr_status
