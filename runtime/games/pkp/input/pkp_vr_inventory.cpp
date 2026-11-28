// SPDX-License-Identifier: GPL-3.0-or-later
// A single back-reach bag. Its native item slots remain authoritative; the
// camera is another choice beside them.
#include "input/pkp_vr_inventory.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "core/pkp_settings.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/notices.h"
#include "nxrt/qpc.h"
#include "nxrt/xr.h"
#include "ui/pkp_menu.h"
#include "render/pkp_vr_handset.h"
#include <atomic>
#include <cmath>
namespace nxrt::games::pkp {
namespace {
enum class Mode { Closed, Drawing, Bag, CameraWait, Camera };
struct State {
  Mode mode = Mode::Closed;
  bool owned[2] = {}, grip[2] = {}, trigger = false, seen_menu = false;
  int hand = 0;
  uint64_t base = 0;
  float forward_x = 0, forward_z = -1;
  uint64_t since = 0, pulse_until = 0, buttons = 0, epoch = 0;
  vr_inventory::Panel panel;
} g;
std::atomic<bool> g_playing{false};
void press(hid::NpadButtonBit button, uint64_t now) {
  g.buttons = hid::btn(button);
  g.pulse_until = now + 100000000ull;
}
void close() {
  if (g.mode != Mode::Closed)
    NXLOG_I("vr", "back bag: closed from mode %d", static_cast<int>(g.mode));
  g.mode = Mode::Closed;
  g.panel = {};
  xr::attach_panel(-1, 0);
}
void frame(bool playing, double, play::GameFrame *) { g_playing = playing; }
void game_frame(::Ctx *) {
  const auto head = xr::head_view();
  const auto left = xr::hand_view(0), right = xr::hand_view(1);
  const uint64_t now = qpc::now_ns();
  if (!xr::running() || !head.valid ||
      !settings::get_bool(settings::Key::VrBackpack) ||
      !settings::get_bool(settings::Key::VrFirstPerson)) {
    close();
    g.owned[0] = g.owned[1] = false;
    return;
  }
  if (g.epoch != head.reference_epoch) {
    close();
    g.epoch = head.reference_epoch;
  }
  const float *q = head.quat;
  float fx = -2 * (q[0] * q[2] + q[3] * q[1]),
        fz = 2 * (q[0] * q[0] + q[1] * q[1]) - 1;
  const float len = std::sqrt(fx * fx + fz * fz);
  if (len >= .15f) {
    fx /= len;
    fz /= len;
    g.forward_x = fx;
    g.forward_z = fz;
  } else {
    fx = g.forward_x;
    fz = g.forward_z;
  }
  bool behind[2] = {};
  for (int h = 0; h < 2; ++h) {
    const auto &hv = h ? right : left;
    if (!hv.grip.valid) {
      g.owned[h] = g.grip[h] = false;
      continue;
    }
    const float dx = hv.grip.pos[0] - head.center[0],
                dy = hv.grip.pos[1] - head.center[1],
                dz = hv.grip.pos[2] - head.center[2];
    behind[h] = !vr_handset::captured(h) && dx * fx + dz * fz < -.08f && dy > -.7f && dy < .3f &&
                dx * dx + dz * dz < .85f * .85f;
    const bool held = hv.squeeze > .5f;
    // Capture even before the squeeze: no morph animation may begin inside the
    // bag zone.
    if (behind[h])
      g.owned[h] = true;
    else if (!held)
      g.owned[h] = false;
    if (held && !g.grip[h] && behind[h]) {
      if (g.mode == Mode::Closed && g_playing && !menu_has_selection()) {
        g.mode = Mode::Drawing;
        NXLOG_I("vr", "back bag: drawing from hand %d", h);
        g.hand = h;
        g.since = now;
        xr::haptic(h, .18f, .03f);
      } else if (h == g.hand &&
                 (g.mode == Mode::Bag || g.mode == Mode::Camera)) {
        press(hid::kBtnB, now);
        close();
        xr::haptic(h, .18f, .03f);
      }
    }
    g.grip[h] = held;
  }
  const auto &holding = g.hand ? right : left;
  if (g.mode == Mode::Drawing) {
    if (!holding.grip.valid || now - g.since > 3000000000ull)
      close();
    else if (!behind[g.hand]) {
      press(hid::kBtnX, now);
      g.mode = Mode::Bag;
      NXLOG_I("vr", "back bag: opening native inventory");
      g.since = now;
      g.seen_menu = false;
      notices::post("vr-bag",
                    "Bag: use the item slots. Point at the camera beside the "
                    "bag and squeeze trigger for Photo Mode.",
                    5);
    } else if (!g.grip[g.hand])
      close();
  }
  g.panel = {};
  if (g.mode == Mode::Bag && holding.grip.valid) {
    if (menu_has_selection())
      g.seen_menu = true;
    else if ((g.seen_menu && now - g.since > 400000000ull) ||
             (!g.seen_menu && now - g.since > 2000000000ull)) {
      close();
      return;
    }
    g.panel.active = true;
    for (int i = 0; i < 3; ++i)
      g.panel.center[i] = holding.grip.pos[i];
    g.panel.center[1] += .25f;
    g.panel.right[0] = -fz;
    g.panel.right[2] = fx;
    const auto &other = g.hand ? left : right;
    const bool trigger = other.trigger > .6f;
    if (other.aim.valid && now - g.since > 400000000ull) {
      const auto &a = other.aim;
      const float *aq = a.quat;
      const float ray[3] = {-2 * (aq[0] * aq[2] + aq[3] * aq[1]),
                            -2 * (aq[1] * aq[2] - aq[3] * aq[0]),
                            2 * (aq[0] * aq[0] + aq[1] * aq[1]) - 1};
      const float denom = ray[0] * fx + ray[2] * fz;
      if (std::fabs(denom) > .01f) {
        const float t = ((g.panel.center[0] - a.pos[0]) * fx +
                         (g.panel.center[2] - a.pos[2]) * fz) /
                        denom;
        const float dx = a.pos[0] + ray[0] * t - g.panel.center[0],
                    dy = a.pos[1] + ray[1] * t - g.panel.center[1],
                    dz = a.pos[2] + ray[2] * t - g.panel.center[2];
        const float x = dx * g.panel.right[0] + dz * g.panel.right[2];
        g.panel.camera_hover =
            t > 0 && t < 2 && x > .47f && x < .67f && dy > -.1f && dy < .1f;
        if (g.panel.camera_hover && trigger && !g.trigger) {
          press(hid::kBtnB, now);
          g.mode = Mode::CameraWait;
          NXLOG_I("vr", "back bag: camera tile selected");
          g.since = now;
          xr::haptic(1 - g.hand, .25f, .04f);
        }
      }
    }
    g.trigger = trigger;
  } else
    g.trigger = false;
  if (g.mode == Mode::CameraWait && now - g.since > 350000000ull && g_playing &&
      !menu_has_selection()) {
    // Let the clean world replace the bag image before keeping it as the photo
    // backdrop.
    xr::attach_panel(g.hand, .45f);
    press(hid::kBtnMinus, now);
    g.mode = Mode::Camera;
    NXLOG_I("vr", "back bag: opening held photo camera");
    g.since = now;
    g.seen_menu = false;
  }
  if (g.mode == Mode::CameraWait && now - g.since > 2000000000ull)
    close();
  if (g.mode == Mode::Camera) {
    const uint64_t manager = guest::deref(g.base + layout::kCameraManager);
    const bool photo =
        guest::ok(manager, layout::kActiveCameraIndex + 1) &&
        guest::rd<int8_t>(manager + layout::kActiveCameraIndex) == 3;
    if (photo)
      g.seen_menu = true;
    else if ((g.seen_menu && now - g.since > 500000000ull) ||
             (!g.seen_menu && now - g.since > 2000000000ull)) {
      close();
      return;
    }
    const auto &other = g.hand ? left : right;
    const bool trigger = other.trigger > .6f;
    if (trigger && !g.trigger && now - g.since > 500000000ull)
      press(hid::kBtnA, now);
    g.trigger = trigger;
  }
}
void install(const FeatureInstall &in) { g.base = in.base; }
void remove() {
  close();
  g = {};
  g_playing = false;
}
} // namespace
bool vr_inventory::captured(int hand) {
  return hand >= 0 && hand < 2 && (g.owned[hand] || g.mode != Mode::Closed);
}
bool vr_inventory::hide_models() {
  return g.mode == Mode::CameraWait || g.mode == Mode::Camera;
}
bool vr_inventory::photo_panel() { return g.mode == Mode::Camera; }
vr_inventory::Panel vr_inventory::panel() { return g.panel; }
void vr_inventory::merge_input(uint64_t &buttons, uint64_t &capture) {
  for (int h = 0; h < 2; ++h)
    if (captured(h))
      capture |= hid::btn(h ? hid::kBtnR : hid::kBtnL);
  if (g.mode != Mode::Closed)
    capture |= hid::btn(hid::kBtnZR);
  if (qpc::now_ns() < g.pulse_until)
    buttons |= g.buttons;
}
const Feature kVrInventoryFeature = {.name = "vr_inventory",
                                     .install = &install,
                                     .remove = &remove,
                                     .frame = &frame,
                                     .game_frame = &game_frame};
} // namespace nxrt::games::pkp
