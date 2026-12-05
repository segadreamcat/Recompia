// SPDX-License-Identifier: GPL-3.0-or-later
// Strength is the game's contextual Grab (guide text 143), not a wheel skill.
#include "render/pkp_vr_strength.h"
#include "input/pkp_vr_action_context.h"
#include "nxrt/input_source.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_hands.h"
#include "render/pkp_vr_tool_mesh.h"
#include <cmath>
namespace nxrt::games::pkp::vr_strength {
namespace {
struct State {
  bool latched = false, holding = false;
  uint8_t skill = 0;
  uint64_t button = 0;
} g;
} // namespace
void reset() { g = {}; }
bool available(uint8_t skill) {
  if (skill != g.skill)
    g.latched = g.holding = false;
  g.skill = skill;
  const auto button = vr_action_context::button(143);
  if (button) {
    g.latched = true;
    g.button = button;
  } else if (!vr_hands::tool_active(0) && !vr_hands::tool_active(1) &&
             !vr_hands::tool_visible(0) && !vr_hands::tool_visible(1))
    g.latched = g.holding = false;
  return g.latched && !vr_tool_mesh::strength(0).empty() &&
         !vr_tool_mesh::strength(1).empty();
}
void draw(xr::SpatialScene &scene, spatial::Vec3 origin, spatial::Vec3 side,
          spatial::Vec3 fingers, spatial::Vec3 palm, int hand, float grow,
          float curl) {
  using namespace spatial;
  MeshWriter writer(scene);
  const auto mesh = vr_tool_mesh::strength(hand);
  auto at = [&](const float *p) {
    float y = p[1], z = p[2];
    if (y > .35f) {
      const float a = curl * 1.1f * std::clamp((y - .35f) / .35f, 0.f, 1.f),
                  c = std::cos(a), s = std::sin(a), d = y - .35f;
      y = .35f + d * c - z * s;
      z = d * s + z * c;
    }
    return origin + (side * p[0] + fingers * y + palm * z) * (grow * 1.25f);
  };
  for (size_t i = 0; i + 2 < mesh.size(); i += 3)
    writer.triangle(at(mesh[i].point), at(mesh[i + 1].point),
                    at(mesh[i + 2].point), vec(mesh[i].color));
}
void merge_input(uint64_t &buttons, uint64_t &capture, unsigned hands) {
  if (!hands) {
    g.holding = false;
    return;
  }
  capture |= hid::btn(hid::kBtnZR);
  const bool trigger = ((hands & 1) && xr::hand_view(0).trigger > .6f) ||
                       ((hands & 2) && xr::hand_view(1).trigger > .6f);
  if (!trigger)
    g.holding = false;
  else if (vr_action_context::button(143))
    g.holding = true;
  if (g.holding)
    buttons |= g.button;
}
} // namespace nxrt::games::pkp::vr_strength
