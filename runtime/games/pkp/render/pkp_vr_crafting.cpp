// SPDX-License-Identifier: GPL-3.0-or-later
// A tracked workbench over the game's crafting screen. Only ordinary native A
// confirmations are emitted; recipe eligibility, costs and output stay native.
// A on the screen is Confirm (it crafts at once), so while the bench is up the
// controller's own A is held back and three hammer hits are the only way to
// craft. Pointing only moves the cursor. A comes back for a few seconds after a
// hammer craft so the result popups can be dismissed.
#include "render/pkp_vr_crafting.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/qpc.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_camera.h"
#include "render/pkp_vr_hand_mesh.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_photo.h"
#include "ui/pkp_menu_touch.h"
#include "ui/pkp_vr_widgets.h"
#include <atomic>
namespace nxrt::games::pkp {
namespace {
using namespace spatial;
struct State {
  uint64_t base = 0, epoch = 0, last = 0, hit = 0, pulse = 0, a_free = 0;
  std::atomic<uint64_t> seen{0};
  bool active = false, placed = false, grip[2] = {}, trigger[2] = {},
       armed = false;
  int hand = -1, strikes = 0;
  Vec3 center{}, right{}, forward{}, previous{};
} g;
int screen_frame(::Ctx *c, uint64_t, void *) {
  if (guest::ok(c->x[0], 0x100) &&
      guest::rd<uint64_t>(c->x[0]) == g.base + layout::kCraftScreenVtable) {
    g.seen.store(qpc::now_ns());
  }
  return 0;
}
void frame(::Ctx *) {
  const auto head = xr::head_view();
  const auto now = qpc::now_ns(), seen = g.seen.load();
  const bool enabled = xr::running() && head.valid && seen && now >= seen &&
                       now - seen < 250000000ull &&
                       settings::get_bool(settings::Key::VrFirstPerson) &&
                       settings::get_bool(settings::Key::VrPhysicalCrafting) &&
                       !vr_handset::busy() && !vr_inventory::busy() &&
                       !vr_photo::active();
  if (!enabled || head.reference_epoch != g.epoch) {
    g.placed = false;
    g.hand = -1;
    g.strikes = 0;
    g.pulse = 0;
    g.a_free = 0;
    g.last = 0;
    g.armed = false;
    for (int h = 0; h < 2; ++h) {
      g.grip[h] = xr::hand_view(h).squeeze > .6f;
      g.trigger[h] = xr::hand_view(h).trigger > .6f;
    }
  }
  g.epoch = head.reference_epoch;
  g.active = enabled;
  menu_touch::set_crafting_active(enabled);
}
void install(const FeatureInstall &in) {
  g.base = in.base;
  in.hooks.add_entry(in.base + layout::kCraftScreenFrame, &screen_frame);
}
void remove() {
  menu_touch::set_crafting_active(false);
  g.active = g.placed = false;
  g.hand = -1;
  g.pulse = 0;
  g.seen = 0;
}
Vec3 rest() { return g.center + g.right * .38f + Vec3{0, .07f, 0}; }
void image(xr::SpatialScene &scene, Vec3 center, float width, float height) {
  MeshWriter w(scene);
  w.quad(center, g.right, {0, 1, 0}, width, height, {1, 1, 1}, 2);
}
} // namespace
bool vr_crafting::active() { return g.active; }
bool vr_crafting::captured(int hand) { return g.active && g.hand == hand; }
bool vr_crafting::draw(xr::SpatialScene &scene) {
  if (!g.active)
    return false;
  const auto head = xr::head_view();
  if (!head.valid || head.reference_epoch != g.epoch)
    return false;
  const auto now = qpc::now_ns();
  if (!g.placed) {
    g.forward = rotate(head.quat, {0, 0, -1});
    g.forward.y = 0;
    if (length(g.forward) < .2f)
      g.forward = {0, 0, -1};
    g.forward = norm(g.forward);
    g.right = norm(cross(g.forward, {0, 1, 0}));
    g.center = vec(head.center) + g.forward * .65f + Vec3{0, -.72f, 0};
    g.placed = true;
  }
  scene.external_picture = true;
  scene.picture_rect[4] = scene.picture_rect[5] = 0;
  scene.picture_rect[6] = scene.picture_rect[7] = 1;
  MeshWriter w(scene);
  w.rounded_box(g.center, g.right, g.forward, 1.12f, .66f, .07f, .025f,
                {.20f, .09f, .035f});
  for (int x : {-1, 1})
    for (int z : {-1, 1})
      w.rounded_box(g.center + g.right * (x * .46f) + g.forward * (z * .23f) +
                        Vec3{0, -.30f, 0},
                    g.right, {0, 1, 0}, .065f, .58f, .065f, .006f,
                    {.12f, .05f, .02f});
  const Vec3 pad = g.center - g.right * .14f + Vec3{0, .043f, 0};
  w.rounded_box(pad, g.right, g.forward, .42f, .30f, .018f, .015f,
                {.16f, .22f, .24f});
  const Vec3 display = g.center + g.forward * .50f + Vec3{0, .54f, 0};
  image(scene, display, 1.20f, 1.20f);
  vr_widgets::text(
      scene, g.center - g.right * .43f + Vec3{0, .09f, 0} - g.forward * .29f,
      g.right, {0, 1, 0}, .0035f, "3 HITS TO CONFIRM");
  if (g.strikes)
    w.rounded_box(pad + Vec3{0, .035f, 0}, g.right, g.forward,
                  .12f + g.strikes * .03f, .12f, .05f, .008f,
                  {.55f, .36f, .12f});
  Vec3 hammer = rest(), shaft{0, 1, 0}, side = g.right;
  for (int h = 0; h < 2; ++h) {
    const auto hv = xr::hand_view(h);
    const bool grip = hv.squeeze > .6f, trigger = hv.trigger > .6f;
    if (hv.grip.valid && hv.grip.reference_epoch == g.epoch) {
      if (grip && !g.grip[h]) {
        if (g.hand == h) {
          g.hand = -1;
          g.last = 0;
          g.armed = false;
        } else if (g.hand < 0 && length(vec(hv.grip.pos) - rest()) < .20f) {
          g.hand = h;
          g.last = 0;
          xr::haptic(h, .18f, .025f);
        }
      }
      // Ray selection follows the existing focused native pane validation.
      if (trigger && !g.trigger[h] && g.hand != h && hv.aim.valid) {
        const Vec3 ray = rotate(hv.aim.quat, {0, 0, -1}),
                   origin = vec(hv.aim.pos);
        const float den = dot(ray, g.forward);
        if (std::fabs(den) > .1f) {
          const float t = dot(display - origin, g.forward) / den;
          const Vec3 d = origin + ray * t - display;
          const float u = dot(d, g.right) / 1.20f + .5f, v = .5f - d.y / 1.20f;
          if (t > 0 && t < 3 && u >= 0 && u <= 1 && v >= .21875f &&
              v <= .78125f)
            menu_touch::request(u * 1920, (v - .21875f) / .5625f * 1080, 0,
                                false);
        }
      }
    }
    g.grip[h] = grip;
    g.trigger[h] = trigger;
  }
  if (g.hand >= 0) {
    const auto hv = xr::hand_view(g.hand);
    if (!hv.grip.valid || hv.grip.reference_epoch != g.epoch) {
      g.hand = -1;
      g.last = 0;
    } else {
      hammer = vec(hv.grip.pos);
      shaft = rotate(hv.grip.quat, {0, 1, 0});
      side = rotate(hv.grip.quat, {1, 0, 0});
      const Vec3 tip = hammer + shaft * .22f;
      const double dt = g.last ? static_cast<double>(now - g.last) * 1e-9 : 0;
      const Vec3 delta = tip - pad;
      if (delta.y > .10f)
        g.armed = true;
      if (g.armed && dt > .003 && dt < .1 && g.previous.y > pad.y + .045f &&
          tip.y <= pad.y + .045f && std::fabs(dot(delta, g.right)) < .25f &&
          std::fabs(dot(delta, g.forward)) < .20f &&
          (tip.y - g.previous.y) / dt < -.55 && now - g.hit > 250000000ull) {
        g.armed = false;
        g.hit = now;
        xr::haptic(g.hand, .5f, .04f);
        if (++g.strikes == 3) {
          g.strikes = 0;
          g.pulse = now + 90000000ull;
          g.a_free = now + 4000000000ull;
          NXLOG_I("vr", "crafting: three hammer hits, confirming");
        }
      }
      g.previous = tip;
      g.last = now;
    }
  }
  w.rounded_box(hammer + shaft * .08f, side, shaft, .033f, .29f, .033f, .008f,
                {.29f, .13f, .045f});
  w.rounded_box(hammer + shaft * .22f, side, shaft, .20f, .07f, .075f, .012f,
                {.30f, .34f, .38f});
  if (g.hand < 0)
    vr_widgets::text(scene, rest() + Vec3{-.07f, .27f, 0}, g.right, {0, 1, 0},
                     .003f, "GRIP");
  if (g.hit && now - g.hit < 180000000ull)
    for (int i = 0; i < 6; ++i) {
      const float t = static_cast<float>(now - g.hit) * 1e-9f, a = i * 1.0472f;
      w.quad(pad + g.right * (std::cos(a) * t) + g.forward * (std::sin(a) * t) +
                 Vec3{0, .03f + t * .7f - t * t * 3, 0},
             g.right, {0, 1, 0}, .012f, .012f, {1, .65f, .12f});
    }
  return true;
}
void vr_crafting::merge_input(uint64_t &buttons, uint64_t &capture) {
  if (!g.active)
    return;
  const uint64_t now = qpc::now_ns();
  capture |= hid::btn(hid::kBtnL) | hid::btn(hid::kBtnR) |
             hid::btn(hid::kBtnZL) | hid::btn(hid::kBtnZR);
  if (now >= g.a_free)
    capture |= hid::btn(hid::kBtnA);
  buttons |= menu_touch::buttons() & ~hid::btn(hid::kBtnA);
  if (now < g.pulse)
    buttons |= hid::btn(hid::kBtnA);
}
const Feature kVrCraftingFeature = {.name = "vr_crafting",
                                    .install = &install,
                                    .remove = &remove,
                                    .game_frame = &frame};
} // namespace nxrt::games::pkp
