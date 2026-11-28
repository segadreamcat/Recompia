// SPDX-License-Identifier: GPL-3.0-or-later
// Experimental breath-noise gesture. It detects sustained turbulent mic noise,
// not the direction of airflow.
#include "input/pkp_vr_breath.h"
#include "core/pkp_settings.h"
#include "core/pkp_player_pose.h"
#include "render/pkp_vr_camera.h"
#include "input/pkp_play.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/audio_capture.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "nxrt/text.h"
#include "nxrt/xr.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_handset.h"
#include "ui/pkp_menu.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
namespace nxrt::games::pkp {
namespace {
struct State {
    bool open = false, held = false, armed = true, notified = false;
    uint64_t base=0;
    uint64_t checked = 0, last_data = 0, last_noise = 0, start = 0, cooldown = 0;
    float floor = .003f, previous = 0;
    unsigned run = 0, calibration_samples = 0, calibration_blocks = 0;
    std::array<float, 64> calibration{};
} g;
std::atomic<bool> g_playing{false};
void stop() {
    audio_capture::close();
    g.open = g.held = false;
    g.run = 0;
    g.previous = 0;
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
            g.armed = true;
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
                        !menu_has_selection() && !vr_avatar::swimming();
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
        const float threshold = std::max(.0025f, g.floor * 1.8f) / sensitivity;
        // The reference breaths include soft, low-pitched turbulent noise; the old
        // .4 high-frequency gate rejected those. Hysteresis keeps suction through
        // brief changes of tone without requiring a continuous loud hiss.
        const bool noise = !calibrating && rms > threshold * (g.held ? .6f : 1.f) && high > energy * (g.held ? .06f : .12f);
        if (!calibrating && !g.held && !noise)
            g.floor += (rms - g.floor) * (rms < g.floor ? .04f : .0002f);
        if (noise) {
            g.run += static_cast<unsigned>(count);
            g.last_noise = now;
        } else if (now - g.last_noise > 100000000ull) {
            g.run = 0;
            g.armed = true;
        }
        if (g.armed && !g.held && g.run >= 1280 && now >= g.cooldown) {
            g.held = true;
            g.armed = false;
            g.start = now;
            float eye[3],direction[3];
            if(vr_camera::aim_ray(eye,direction,true) && direction[0]*direction[0]+direction[2]*direction[2]>1e-5f) {
                const uint64_t player=guest::deref(guest::deref(g.base+layout::kPlayerManager)+layout::kManagerPlayer);
                player_pose::face(g.base,player,std::atan2(direction[0],direction[2]));
            }
            xr::haptic(0, .1f, .02f);
            NXLOG_I("vr", "breath gesture: inhale held");
        }
    }
    if (now - g.last_data > 2000000000ull) {
        stop();
        g.checked = now;
        return;
    }
    if (g.held && ((now - g.last_noise > 1100000000ull && now - g.start > 3200000000ull) || now - g.start > 12000000000ull)) {
        g.held = false;
        g.run = 0;
        g.cooldown = now + 200000000ull;
        NXLOG_I("vr", "breath gesture: inhale released");
    }
}
void install(const FeatureInstall& in){g.base=in.base;}
void remove() {
    stop();
    g = {};
    g_playing = false;
}
} // namespace
uint64_t vr_breath::buttons() { return g.held ? hid::btn(hid::kBtnY) : 0; }
const Feature kVrBreathFeature = {.name = "vr_breath", .install=&install, .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
