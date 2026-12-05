// SPDX-License-Identifier: GPL-3.0-or-later
// Intentional open-hand waves use the native Talk prompt and ordinary greeting.
#include "input/pkp_vr_greetings.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "core/pkp_resident_census.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_action_context.h"
#include "input/pkp_vr_feeding.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/qpc.h"
#include "nxrt/spatial_math.h"
#include "render/pkp_vr_avatar.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_hands.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_photo.h"
#include "ui/pkp_menu.h"
#include <atomic>
namespace nxrt::games::pkp {
namespace {
using namespace spatial;
struct Wave {
  uint64_t since = 0;
  float extreme = 0, start = 0;
  int direction = 0, turns = 0;
};
struct State {
  uint64_t base = 0, epoch = 0, cooldown = 0, pulse = 0, button = 0;
  std::atomic<bool> playing{false};
  Wave wave[2];
} g;
void frame(bool playing, double, play::GameFrame *) { g.playing = playing; }
void step(::Ctx *c) {
  const auto head = xr::head_view();
  const auto now = qpc::now_ns();
  const auto button = vr_action_context::button(9);
  const bool enabled =
      xr::running() && head.valid && g.playing && button && now >= g.cooldown &&
      settings::get_bool(settings::Key::VrFirstPerson) &&
      settings::get_bool(settings::Key::VrWaveGreetings) &&
      !menu_has_selection() && !vr_inventory::busy() && !vr_handset::busy() &&
      !vr_photo::active() && !vr_avatar::body_visible();
  if (!enabled || head.reference_epoch != g.epoch) {
    g.wave[0] = g.wave[1] = {};
    g.epoch = head.reference_epoch;
    return;
  }
  // Require a live resident in front, in addition to the game's own Talk
  // prompt.
  float eye[3], dir[3];
  resident_census::ActorPosition actors[64];
  bool resident = false;
  if (vr_camera::aim_ray(eye, dir)) {
    const auto player = guest::deref(
        guest::deref(g.base + layout::kPlayerManager) + layout::kManagerPlayer);
    const size_t n = resident_census::actor_positions(c, g.base, actors, 64);
    for (size_t i = 0; i < n; ++i)
      if (actors[i].actor != player) {
        const Vec3 d = Vec3{actors[i].position[0], actors[i].position[1] + 65.f,
                            actors[i].position[2]} -
                       vec(eye);
        const float range = length(d);
        if (range > 20 && range < 220 && dot(norm(d), vec(dir)) > .80f) {
          resident = true;
          break;
        }
      }
  }
  if (!resident) {
    g.wave[0] = g.wave[1] = {};
    return;
  }
  const Vec3 right = rotate(head.quat, {1, 0, 0});
  for (int h = 0; h < 2; ++h) {
    const auto hv = xr::hand_view(h);
    auto &w = g.wave[h];
    const Vec3 d = vec(hv.grip.pos) - vec(head.center);
    if (!hv.grip.valid || hv.grip.reference_epoch != g.epoch ||
        hv.squeeze > .25f || hv.trigger > .25f || vr_hands::tool_active(h) ||
        vr_feeding::captured(h) || d.y < -.25f || d.y > .45f ||
        length(d) > .90f) {
      w = {};
      continue;
    }
    const float x = dot(d, right);
    if (!w.since || now - w.since > 1600000000ull) {
      w = {now, x, x, 0, 0};
      continue;
    }
    if (!w.direction) {
      if (std::fabs(x - w.start) > .07f) {
        w.direction = x > w.start ? 1 : -1;
        w.extreme = x;
      }
      continue;
    }
    if ((x - w.extreme) * w.direction > 0)
      w.extreme = x;
    else if ((w.extreme - x) * w.direction > .08f) {
      ++w.turns;
      w.direction = -w.direction;
      w.extreme = x;
    }
    if (w.turns >= 3) {
      g.button = button;
      g.pulse = now + 100000000ull;
      g.cooldown = now + 5000000000ull;
      g.wave[0] = g.wave[1] = {};
      xr::haptic(h, .15f, .03f);
      break;
    }
  }
}
void install(const FeatureInstall &in) { g.base = in.base; }
void remove() {
  g.playing = false;
  g.pulse = g.cooldown = g.epoch = 0;
  g.wave[0] = g.wave[1] = {};
}
} // namespace
uint64_t vr_greetings::buttons() {
  return xr::running() && qpc::now_ns() < g.pulse ? g.button : 0;
}
const Feature kVrGreetingsFeature = {.name = "vr_greetings",
                                     .install = &install,
                                     .remove = &remove,
                                     .frame = &frame,
                                     .game_frame = &step};
} // namespace nxrt::games::pkp
