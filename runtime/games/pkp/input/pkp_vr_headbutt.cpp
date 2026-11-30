// SPDX-License-Identifier: GPL-3.0-or-later
#include "input/pkp_vr_headbutt.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_feeding.h"
#include "input/pkp_vr_headbutt_gesture.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/qpc.h"
#include "nxrt/xr.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_photo.h"
#include "ui/pkp_menu.h"
#include <atomic>
#include <cmath>
namespace nxrt::games::pkp {
namespace {
struct State {
    uint64_t widget = 0, seen = 0, context = 0, pulse_until = 0, button = 0;
    std::atomic<bool> playing{false};
    vr_headbutt::Gesture gesture;
} g;
void note(uint64_t widget, bool headbutt, uint32_t code) {
    if (!headbutt) {
        if (widget == g.widget) {
            g.seen = 0;
            g.context = 0;
            g.pulse_until = 0;
        }
        return;
    }
    using namespace hid;
    constexpr NpadButtonBit bits[] = {kBtnLeft,  kBtnRight, kBtnUp, kBtnDown, kBtnY,  kBtnA,  kBtnX,      kBtnB,
                                      kBtnMinus, kBtnPlus,  kBtnL,  kBtnR,    kBtnZL, kBtnZR, kBtnStickL, kBtnStickR};
    if (code >= std::size(bits)) {
        g.button = 0;
        return;
    }
    g.button = btn(bits[code]);
    g.widget = widget;
    g.context = widget;
    g.seen = qpc::now_ns();
}
void guide(::Ctx* c, uint64_t, void*) {
    // The guide fill retains its localized text-bank index in w22; w0 is
    // already the game's resolved (and remapped) native button code.
    note(c->x[19], (c->x[22] & 255) == layout::kHeadbuttGuideText, static_cast<uint32_t>(c->x[0]) & 255);
}
void message(::Ctx* c, uint64_t, void*) {
    // The other fill keeps its copied message descriptor at sp+8.
    const auto msg = c->x[31] + layout::kCrossGuideMessageStack;
    const bool headbutt = guest::ok(msg, 9) && guest::rd<uint32_t>(msg) == layout::kGuideTextKind &&
                          guest::rd<uint8_t>(msg + 8) == layout::kHeadbuttGuideText;
    note(c->x[19], headbutt, static_cast<uint32_t>(c->x[0]) & 255);
}
void frame(bool playing, double, play::GameFrame*) { g.playing = playing; }
void game_frame(::Ctx*) {
    if (!xr::wanted()) return;
    const auto now = qpc::now_ns();
    const auto head = xr::head_view();
    const bool available = xr::running() && g.playing && vr_camera::follows_player() && vr_camera::first_person_active() &&
                           settings::get_bool(settings::Key::VrWhipCast) && g.seen && now >= g.seen && now - g.seen < 200000000ull &&
                           !menu_has_selection() && !vr_inventory::busy() && !vr_handset::busy() && !vr_photo::active() &&
                           !vr_avatar::swimming() && !vr_feeding::captured(0) && !vr_feeding::captured(1);
    if (!available) {
        g.gesture.reset();
        g.pulse_until = 0;
        return;
    }
    const auto* q = head.quat;
    const float fx = -2.f * (q[0] * q[2] + q[3] * q[1]), fy = 2.f * (q[3] * q[0] - q[1] * q[2]),
                fz = 2.f * (q[0] * q[0] + q[1] * q[1]) - 1.f;
    if (g.gesture.update(head.valid, g.context, head.reference_epoch, head.center[0], head.center[2], fx, fz,
                         std::atan2(fy, std::hypot(fx, fz)), now)) {
        g.pulse_until = now + 120000000ull;
        xr::haptic(0, .12f * static_cast<float>(settings::get_double(settings::Key::VrHapticStrength)), .03f);
        NXLOG_I("vr", "physical headbutt: native tree interaction requested");
    }
}
void install(const FeatureInstall& in) {
    if (!xr::wanted()) return;
    in.hooks.add_inline(in.base + layout::kCrossGuideStores[0], &message);
    in.hooks.add_inline(in.base + layout::kCrossGuideStores[1], &guide);
}
void remove() {
    g.widget = g.seen = g.context = g.pulse_until = g.button = 0;
    g.playing = false;
    g.gesture.reset();
}
} // namespace
uint64_t vr_headbutt::buttons() { return qpc::now_ns() < g.pulse_until ? g.button : 0; }
const Feature kVrHeadbuttFeature = {
    .name = "vr_headbutt", .install = &install, .remove = &remove, .frame = &frame, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
