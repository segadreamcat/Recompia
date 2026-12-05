// SPDX-License-Identifier: GPL-3.0-or-later
// World-space presentation of native HUD/menu pixels and device surfaces.
#include "render/pkp_vr_hud_sheet.h"
#include "core/pkp_vr_values.h"
#include "input/pkp_vr_inventory.h"
#include "nxrt/rect_region.h"
#include "nxrt/spatial_mesh.h"
#include "render/pkp_vr_backpack.h"
#include "render/pkp_vr_crafting.h"
#include "render/pkp_vr_handset.h"
#include "render/pkp_vr_photo.h"
#include "ui/pkp_vr_dialogue.h"
#include "ui/pkp_vr_world_labels.h"
namespace nxrt::games::pkp {
namespace {
using namespace spatial;
using V = Vec3;
constexpr float kPi = 3.14159265359f;
struct State {
  bool ui_placed = false;
  V ui_center, ui_target;
  float ui_yaw = 0, ui_target_yaw = 0;
} g;
} // namespace
void vr_hud_sheet::reset() { g.ui_placed = false; }
void vr_hud_sheet::draw(xr::SpatialScene &scene, const xr::EyeView &head,
                        uint64_t now, const float *hud, const float *hole) {
  if (vr_crafting::draw(scene))
    return;
  if (vr_photo::active()) {
    vr_photo::draw(scene);
    return;
  }
  if (vr_handset::active()) {
    vr_handset::draw(scene);
    return;
  }
  const auto panel = vr_inventory::panel();
  if (panel.active) {
    vr_backpack::draw(scene, panel);
    return;
  }
  if (vr_inventory::hide_models())
    return;
  if (vr_dialogue::draw(scene, hud))
    return;
  static uint64_t last = now;
  const float dt = std::min(static_cast<float>(now - last) * 1e-9f, .1f);
  last = now;
  const float dist = vr_value("ui_distance", 1.5, 0.6, 4.0),
              width = vr_value("ui_width", 1.7, 0.5, 5.0);
  const float follow = vr_value("ui_follow", 40, 10, 120) * kPi / 180;
  V fwd = rotate(head.quat, {0, 0, -1});
  fwd.y = 0;
  if (fwd.x * fwd.x + fwd.z * fwd.z < 1e-4f)
    fwd = {0, 0, -1};
  fwd = norm(fwd);
  const float yaw = std::atan2(fwd.x, -fwd.z);
  const V eye = vec(head.center);
  const V want =
      eye + fwd * dist +
      V{0, vr_value("ui_height", 0.0, -1.0, 1.0), 0}; // level with the eyes
  float turn = yaw - g.ui_yaw;
  while (turn > kPi)
    turn -= 2 * kPi;
  while (turn < -kPi)
    turn += 2 * kPi;
  const V off = g.ui_center - eye;
  const float away = std::sqrt(off.x * off.x + off.z * off.z);
  if (!g.ui_placed) {
    g.ui_placed = true;
    g.ui_center = g.ui_target = want;
    g.ui_yaw = g.ui_target_yaw = yaw;
  } else if (std::fabs(turn) > follow || std::fabs(away - dist) > .6f) {
    g.ui_target = want;
    g.ui_target_yaw = yaw;
  }
  // glide toward the target (about a third of a second)
  const float a = std::min(1.f, dt * 6);
  g.ui_center = g.ui_center + (g.ui_target - g.ui_center) * a;
  float dy = g.ui_target_yaw - g.ui_yaw;
  while (dy > kPi)
    dy -= 2 * kPi;
  while (dy < -kPi)
    dy += 2 * kPi;
  g.ui_yaw += dy * a;
  const V right{std::cos(g.ui_yaw), 0, std::sin(g.ui_yaw)}, up{0, 1, 0};
  const float hw = width * .5f,
              hh = hw * hud[3] / hud[2] *
                   1.f; // the band's own shape (16:9 at full HUD)
  const auto labels = vr_world_labels::snapshot();
  // Extend the source only as far as active labels need. Keeping the crop
  // tight preserves HUD texel density without allocating larger picture images.
  if (labels.count) {
    auto *r = scene.picture_rect + 4;
    float x0 = r[0], y0 = r[1], x1 = r[0] + r[2], y1 = r[1] + r[3];
    for (uint32_t i = 0; i < labels.count; ++i) {
      const auto &p = labels.rects[i];
      x0 = std::min(x0, p[0]);
      y0 = std::min(y0, p[1]);
      x1 = std::max(x1, p[0] + p[2]);
      y1 = std::max(y1, p[1] + p[3]);
    }
    r[0] = x0;
    r[1] = y0;
    r[2] = x1 - x0;
    r[3] = y1 - y0;
  }
  const float *source = scene.picture_rect + 4;
  MeshWriter writer(scene);
  // the sheet in band coordinates (u right, v down), cut around the hole the
  // watch's wheel leaves
  auto rect = [&](float u0, float v0, float u1, float v1) {
    if (u1 <= u0 || v1 <= v0)
      return;
    auto at = [&](float u, float v) {
      return g.ui_center + right * ((u - .5f) * 2 * hw) +
             up * ((.5f - v) * 2 * hh);
    };
    const V white{1, 1, 1};
    auto uv = [&](float u, float v) {
      return V{(hud[0] + u * hud[2] - source[0]) / source[2],
               (hud[1] + v * hud[3] - source[1]) / source[3], 0};
    };
    writer.triangle(at(u0, v0), at(u0, v1), at(u1, v1), white, 2, uv(u0, v0),
                    uv(u0, v1), uv(u1, v1));
    writer.triangle(at(u0, v0), at(u1, v1), at(u1, v0), white, 2, uv(u0, v0),
                    uv(u1, v1), uv(u1, v0));
  };
  RectPieces<> pieces({0, 0, 1, 1});
  auto subtract = [&](const float *p, float pad) {
    pieces.subtract({(p[0] - pad - hud[0]) / hud[2],
                     (p[1] - pad - hud[1]) / hud[3],
                     (p[0] + p[2] + pad - hud[0]) / hud[2],
                     (p[1] + p[3] + pad - hud[1]) / hud[3]});
  };
  if (hole && hole[2] > 0)
    subtract(hole, .012f * hud[2]);
  for (uint32_t i = 0; i < labels.count; ++i)
    subtract(labels.rects[i].data(), 0);
  for (size_t i = 0; i < pieces.count; ++i) {
    const auto &p = pieces.values[i];
    rect(p.x0, p.y0, p.x1, p.y1);
  }
  vr_world_labels::draw(scene, head, labels);
}
} // namespace nxrt::games::pkp
