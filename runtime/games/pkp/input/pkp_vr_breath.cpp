// SPDX-License-Identifier: GPL-3.0-or-later
// Experimental breath-noise gesture. It detects sustained turbulent mic noise,
// not the direction of airflow.
#include "input/pkp_vr_breath.h"
#include "core/pkp_player_pose.h"
#include "core/pkp_settings.h"
#include "input/pkp_play.h"
#include "input/pkp_vr_feeding.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/audio_capture.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "nxrt/text.h"
#include "nxrt/xr.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_photo.h"
#include "ui/pkp_menu.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
namespace nxrt::games::pkp {
namespace {
// Voicing repeats at a pitch period; turbulent inhalation is mostly aperiodic.
// Compare 20 ms windows over 50-400 Hz, after removing each window's DC offset.
struct SpeechGate {
    std::array<float, 640> history{};
    unsigned filled = 0, voiced_samples = 0, veto_samples = 0;
    bool update(const float* block, size_t count, bool loud) {
        std::move(history.begin() + count, history.end(), history.begin());
        std::copy_n(block, count, history.end() - count);
        filled = std::min<unsigned>(640, filled + static_cast<unsigned>(count));
        bool periodic = false;
        if (loud && filled == history.size()) {
            float a = 0, aa = 0;
            for (size_t i = 320; i < 640; ++i) {
                a += history[i];
                aa += history[i] * history[i];
            }
            aa = std::max(0.f, aa - a * a / 320.f);
            for (size_t lag = 40; lag <= 320 && !periodic; lag += 2) {
                float b = 0, bb = 0, ab = 0;
                for (size_t i = 320; i < 640; ++i) {
                    const float y = history[i - lag];
                    b += y;
                    bb += y * y;
                    ab += history[i] * y;
                }
                bb = std::max(0.f, bb - b * b / 320.f);
                ab -= a * b / 320.f;
                periodic = ab > 0 && aa * bb > 1e-18f && ab * ab > .68f * .68f * aa * bb;
            }
        }
        voiced_samples = periodic ? std::min<unsigned>(640, voiced_samples + static_cast<unsigned>(count)) : 0;
        // Require 40 ms of voicing; veto adjacent consonants and short word gaps.
        veto_samples = voiced_samples >= 640 ? 9600 : veto_samples - std::min<unsigned>(veto_samples, count);
        return veto_samples != 0;
    }
};
struct State {
    bool open = false, held = false, armed = false, notified = false, usable = false;
    float rms = 0, threshold = .0032f;
    uint64_t diagnostic = 0;
    uint64_t base = 0;
    uint64_t checked = 0, last_data = 0, last_noise = 0, start = 0, cooldown = 0;
    float floor = .003f, previous = 0;
    SpeechGate speech;
    unsigned quiet_samples = 0, run = 0, calibration_samples = 0, calibration_blocks = 0;
    std::array<float, 64> calibration{};
} g;
std::atomic<bool> g_playing{false};
void stop() {
    audio_capture::close();
    g.open = g.held = false;
    g.run = 0;
    g.previous = 0;
    g.speech = {};
    g.quiet_samples = 0;
    g.armed = false;
}
void frame(bool playing, double, play::GameFrame*) { g_playing = playing; }
void game_frame(::Ctx*) {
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
        for (const auto& device : audio_capture::devices()) {
            const auto name = text::lower_trim(device.name);
            NXLOG_I("vr", "microphone available: %s", device.name.c_str());
            if (name.find("virtual desktop") == std::string::npos && name.find("oculus") == std::string::npos &&
                name.find("quest") == std::string::npos)
                continue;
            if (!audio_capture::open(device.id))
                continue;
            g.open = true;
            g.calibration_samples = g.calibration_blocks = 0;
            g.last_data = now;
            g.floor = .003f;
            g.armed = false;
            NXLOG_I("vr", "breath input: headset microphone opened (%s); local analysis only", device.name.c_str());
            if (!g.notified) {
                notices::post("vr-breath",
                              "Headset mic opened. Breath input calibrates briefly; "
                              "breathe normally to inhale; Hold Y also works.",
                              5);
                g.notified = true;
            }
            break;
        }
        return;
    }
    // A native collection action may temporarily leave the free-play input context. Keep its Y hold continuous.
    // Resting an idle hand beside the hip/back is an attack guard, not an active inventory interaction.
    const bool usable = (g_playing || (g.held && play_follow_live())) && !vr_handset::busy() && !vr_inventory::busy() &&
                        !vr_photo::active() && !menu_has_selection() && !vr_avatar::body_visible() && !vr_feeding::captured(0) && !vr_feeding::captured(1);
    g.usable = usable;
    if (!usable) {
        audio_capture::clear();
        g.held = false;
        g.run = 0;
        g.last_noise = 0;
        g.speech = {};
        g.previous = 0;
        g.quiet_samples = 0;
        g.armed = false;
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
            const float x = block[i] = std::isfinite(block[i]) ? block[i] : 0;
            energy += x * x;
            const float d = x - g.previous;
            high += d * d;
            g.previous = x;
        }
        const float rms = std::sqrt(energy / static_cast<float>(count));
        // A lower-quartile quiet estimate survives a breath during startup instead
        // of learning that breath as room noise.
        const bool calibrating = g.calibration_samples < 6400;
        if (calibrating) {
            g.calibration_samples += static_cast<unsigned>(count);
            if (g.calibration_blocks < g.calibration.size())
                g.calibration[g.calibration_blocks++] = rms;
            if (g.calibration_samples >= 6400 && g.calibration_blocks) {
                auto quiet = g.calibration;
                std::sort(quiet.begin(), quiet.begin() + g.calibration_blocks);
                g.floor = std::clamp(quiet[g.calibration_blocks / 4], .0002f, .01f);
            }
        }
        const float sensitivity = static_cast<float>(settings::get_double(settings::Key::VrBreathSensitivity));
        const float threshold = std::max(.0032f, g.floor * 2.4f) / sensitivity;
        g.rms = rms;
        g.threshold = threshold;
        const bool speech = g.speech.update(block, count, rms > threshold);
        if (speech) {
            if (g.held)
                NXLOG_I("vr", "breath gesture: speech cancelled inhale");
            g.held = false;
            g.run = 0;
            g.quiet_samples = rms < threshold ? std::min<unsigned>(4800, g.quiet_samples + static_cast<unsigned>(count)) : 0;
            g.armed = g.quiet_samples >= 4800;
            continue;
        }
        // The reference breaths include soft, low-pitched turbulent noise; the old
        // .4 high-frequency gate rejected those. Hysteresis keeps suction through
        // brief changes of tone without requiring a continuous loud hiss.
        const bool noise = !calibrating && rms > threshold * (g.held ? .8f : 1.f) && high > energy * (g.held ? .06f : .12f);
        if (!calibrating && !g.held && !noise)
            g.floor += (rms - g.floor) * (rms < g.floor ? .04f : .0002f);
        if (noise) {
            if (g.armed)
                g.run += static_cast<unsigned>(count);
            g.last_noise = now;
            g.quiet_samples = 0;
        } else {
            g.quiet_samples = std::min<unsigned>(4800, g.quiet_samples + static_cast<unsigned>(count));
            if (g.quiet_samples >= 800)
                g.run = 0;
            if (g.quiet_samples >= 4800)
                g.armed = true;
        }
        // A fresh quiet pause and sustained onset exclude brief consonants and handling clicks.
        if (g.armed && !g.held && g.run >= 5760 && now >= g.cooldown) {
            g.held = true;
            g.armed = false;
            g.start = now;
            float eye[3], direction[3];
            if (vr_camera::aim_ray(eye, direction, true) && direction[0] * direction[0] + direction[2] * direction[2] > 1e-5f) {
                const uint64_t player = guest::deref(guest::deref(g.base + layout::kPlayerManager) + layout::kManagerPlayer);
                player_pose::face(g.base, player, std::atan2(direction[0], direction[2]));
            }
            xr::haptic(0, .1f, .02f);
            NXLOG_I("vr", "breath gesture: inhale held");
        }
    }
    if (now - g.diagnostic > 10000000000ull) {
        g.diagnostic = now;
        NXLOG_I("vr", "breath mic: level %.2fx, floor %.5f, armed %d, speech veto %d, held %d", g.rms / std::max(g.threshold, .00001f),
                g.floor, g.armed, g.speech.veto_samples != 0, g.held);
    }
    if (now - g.last_data > 2000000000ull) {
        stop();
        g.checked = now;
        return;
    }
    if (g.held && ((now - g.last_noise > 750000000ull && now - g.start > 2200000000ull) || now - g.start > 12000000000ull)) {
        g.held = false;
        g.run = 0;
        g.cooldown = now + 200000000ull;
        NXLOG_I("vr", "breath gesture: inhale released");
    }
}
void install(const FeatureInstall& in) { g.base = in.base; }
void remove() {
    stop();
    g = {};
    g_playing = false;
}
} // namespace
vr_breath::Status vr_breath::status() {
    const bool speech = g.speech.veto_samples != 0;
    const char* label = !settings::get_bool(settings::Key::VrBreathInhale) ? "MIC OFF"
                        : !g.open                                          ? "MIC NOT CONNECTED"
                        : !g.usable                                        ? "MIC PAUSED - MENU"
                        : g.calibration_samples < 6400                     ? "MIC CALIBRATING"
                        : qpc::now_ns() - g.last_data > 500000000ull       ? "NO MIC AUDIO"
                        : speech                                           ? "SPEECH BLOCKS INHALE"
                        : g.held                                           ? "INHALING"
                        : g.rms > g.threshold                              ? "BREATH DETECTING"
                        : g.armed                                          ? "MIC READY"
                                                                           : "PAUSE THEN INHALE";
    return {label, std::clamp(g.rms / std::max(g.threshold, .00001f), 0.f, 2.f), speech, g.held};
}
uint64_t vr_breath::buttons() { return g.held ? hid::btn(hid::kBtnY) : 0; }
const Feature kVrBreathFeature = {.name = "vr_breath", .install = &install, .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
