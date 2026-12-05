// SPDX-License-Identifier: GPL-3.0-or-later
#include "input/pkp_vr_action_context.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "nxrt/input_source.h"
#include "nxrt/qpc.h"
#include "nxrt/xr.h"
#include <array>
namespace nxrt::games::pkp {
namespace {
struct Guide {
    uint64_t widget = 0, seen = 0, button = 0;
};
std::array<Guide, 256> guides;
void note(uint64_t widget, int text, uint32_t code) {
    using namespace hid;
    constexpr NpadButtonBit bits[] = {kBtnLeft,  kBtnRight, kBtnUp, kBtnDown, kBtnY,  kBtnA,  kBtnX,      kBtnB,
                                      kBtnMinus, kBtnPlus,  kBtnL,  kBtnR,    kBtnZL, kBtnZR, kBtnStickL, kBtnStickR};
    for (auto& g : guides)
        if (g.widget == widget)
            g = {};
    if (text >= 0 && text < 256 && code < std::size(bits))
        guides[text] = {widget, qpc::now_ns(), btn(bits[code])};
}
void guide(::Ctx* c, uint64_t, void*) { note(c->x[19], c->x[22] & 255, c->x[0] & 255); }
void message(::Ctx* c, uint64_t, void*) {
    const auto p = c->x[31] + layout::kCrossGuideMessageStack;
    note(c->x[19], guest::ok(p, 9) && guest::rd<uint32_t>(p) == layout::kGuideTextKind ? guest::rd<uint8_t>(p + 8) : -1, c->x[0] & 255);
}
void install(const FeatureInstall& in) {
    if (!xr::wanted())
        return;
    in.hooks.add_inline(in.base + layout::kCrossGuideStores[0], &message);
    in.hooks.add_inline(in.base + layout::kCrossGuideStores[1], &guide);
}
void remove() { guides = {}; }
} // namespace
uint64_t vr_action_context::button(uint8_t text) {
    const auto& g = guides[text];
    const auto now = qpc::now_ns();
    return g.seen && now >= g.seen && now - g.seen < 200000000ull ? g.button : 0;
}
uint64_t vr_action_context::context(uint8_t text) { return button(text) ? guides[text].widget : 0; }
const Feature kVrActionContextFeature = {.name = "vr_action_context", .install = &install, .remove = &remove};
} // namespace nxrt::games::pkp
