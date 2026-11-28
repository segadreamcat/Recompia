// SPDX-License-Identifier: GPL-3.0-or-later
// Experimental breath-noise gesture. It detects sustained turbulent mic noise, not the direction of airflow.
#include "input/pkp_vr_breath.h"
#include "input/pkp_vr_inventory.h"
#include "render/pkp_vr_avatar.h"
#include "core/pkp_settings.h"
#include "ui/pkp_menu.h"
#include "nxrt/audio_capture.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "nxrt/text.h"
#include "nxrt/xr.h"
#include <algorithm>
#include <cmath>
#include <atomic>
namespace nxrt::games::pkp {
namespace {
struct State {
    bool open = false, held = false, armed = true, notified = false;
    uint64_t checked = 0, last_data = 0, last_noise = 0, start = 0, cooldown = 0;
    float floor = .003f, previous = 0;
    unsigned run = 0, calibration_samples = 0;
} g;
std::atomic<bool> g_playing{false};
void stop() {
    audio_capture::close();
    g.open = g.held = false;
    g.run = 0;
    g.previous = 0;
}
void frame(bool playing, double, play::GameFrame *) { g_playing = playing; }
void game_frame(::Ctx *) {
    const uint64_t now = qpc::now_ns();
    const bool enabled =
        xr::running() && settings::get_bool(settings::Key::VrBreathInhale) && settings::get_bool(settings::Key::VrFirstPerson);
    if (!enabled) {
        if (g.open)
            stop();
        g.held = false;
        return;
    }
    if (!g.open) {
        if (now - g.checked < 5000000000ull)
            return;
        g.checked = now;
        for (const auto &device : audio_capture::devices()) {
            const auto name = text::lower_trim(device.name);
            NXLOG_I("vr", "microphone available: %s", device.name.c_str());
            if (name.find("virtual desktop") == std::string::npos && name.find("oculus") == std::string::npos &&
                name.find("quest") == std::string::npos)
                continue;
            if (!audio_capture::open(device.id))
                continue;
            g.open = true;
            g.calibration_samples = 0;
            g.last_data = now;
            g.floor = .003f;
            g.armed = true;
            NXLOG_I("vr", "breath input: headset microphone opened (%s); local analysis only", device.name.c_str());
            if (!g.notified) {
                notices::post("vr-breath", "Headset mic opened. Breath input calibrates for two seconds of quiet play; Hold Y also works.",
                              5);
                g.notified = true;
            }
            break;
        }
        return;
    }
    const bool usable =
        g_playing && !menu_has_selection() && !vr_avatar::swimming() && !vr_inventory::captured(0) && !vr_inventory::captured(1);
    if (!usable) {
        audio_capture::clear();
        g.held = false;
        g.run = 0;
        g.last_noise = 0;
        g.last_data = now;
        return;
    }
    float block[160];
    // Bound catch-up work. Never play a delayed breath after a long render stall.
    for (int n = 0; n < 20; ++n) {
        const size_t count = audio_capture::read(block, 160);
        if (!count)
            break;
        g.last_data = now;
        float energy = 0, high = 0;
        for (size_t i = 0; i < count; ++i) {
            const float x = std::isfinite(block[i]) ? block[i] : 0;
            energy += x * x;
            const float d = x - g.previous;
            high += d * d;
            g.previous = x;
        }
        const float rms = std::sqrt(energy / static_cast<float>(count));
        const bool calibrating = g.calibration_samples < 32000;
        if (calibrating)
            g.calibration_samples += static_cast<unsigned>(count);
        if (calibrating)
            g.floor += (rms - g.floor) * .05f;
        else if (!g.held)
            g.floor += (rms - g.floor) * (rms < g.floor ? .08f : .001f);
        const float sensitivity = static_cast<float>(settings::get_double(settings::Key::VrBreathSensitivity));
        const float threshold = std::max(.008f / sensitivity, g.floor * 2.8f);
        const bool noise = !calibrating && rms > threshold && high > energy * .4f;
        if (noise) {
            g.run += static_cast<unsigned>(count);
            g.last_noise = now;
        } else if (now - g.last_noise > 100000000ull) {
            g.run = 0;
            g.armed = true;
        }
        if (g.armed && !g.held && g.run >= 3200 && now >= g.cooldown) {
            g.held = true;
            g.armed = false;
            g.start = now;
            xr::haptic(0, .1f, .02f);
            NXLOG_I("vr", "breath gesture: inhale held");
        }
    }
    if (now - g.last_data > 2000000000ull) {
        stop();
        g.checked = now;
        return;
    }
    if (g.held && (now - g.last_noise > 140000000ull || now - g.start > 2500000000ull)) {
        g.held = false;
        g.run = 0;
        g.cooldown = now + 600000000ull;
        NXLOG_I("vr", "breath gesture: inhale released");
    }
}
void remove() {
    stop();
    g = {};
    g_playing = false;
}
} // namespace
uint64_t vr_breath::buttons() { return g.held ? hid::btn(hid::kBtnY) : 0; }
const Feature kVrBreathFeature = {.name = "vr_breath", .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
