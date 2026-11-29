// SPDX-License-Identifier: GPL-3.0-or-later
// Keep camera obstructions opaque in first-person VR; authored gameplay visibility is independent.
#include "render/pkp_vr_obstruction.h"
#include "core/pkp_guest.h"
#include "core/pkp_layout.h"
#include "core/pkp_settings.h"
#include "nxrt/dispatch.h"
#include "nxrt/log.h"
#include "nxrt/xr.h"
#include "render/pkp_vr_camera.h"
#include <atomic>
#include <cmath>
namespace nxrt::games::pkp {
namespace {
struct State {
    uint64_t base = 0, slot = 0, original_address = 0, thunk = 0;
    std::atomic<GuestFn> original{nullptr};
    std::atomic<bool> active{false}, logged{false};
} g;
void bind(::Ctx* c) {
    const uint64_t object = c->x[0], data = guest::deref(object + layout::kObstructorData);
    uint64_t bound_target_y = 0;
    float original_target_y = 0;
    if (g.active.load(std::memory_order_relaxed) && guest::ok(object, layout::kObstructorBindingBytes) &&
        guest::ok(data, layout::kObstructorDataBytes)) {
        const float radius = guest::rd<float>(data + layout::kObstructorRadius);
        const uint64_t scratch = (c->x[31] - 0x100) & ~uint64_t{15};
        if (std::isfinite(radius) && radius > 0.f && guest::ok(scratch, 0x80)) {
            // The native binder is a leaf. Private argument copies below SP survive until it returns. Keep the authored radius valid, but
            // place the camera cutout below all playable block rows, without changing another camera's shared material state.
            std::memcpy(reinterpret_cast<void*>(scratch), reinterpret_cast<const void*>(object), layout::kObstructorBindingBytes);
            std::memcpy(reinterpret_cast<void*>(scratch + 0x40), reinterpret_cast<const void*>(data), layout::kObstructorDataBytes);
            guest::wr<uint64_t>(scratch + layout::kObstructorData, scratch + 0x40);
            guest::wr<float>(scratch + 0x40 + layout::kObstructorTarget + sizeof(float), -100000.f);
            c->x[0] = scratch;
            if (!g.logged.load(std::memory_order_relaxed)) {
                const uint64_t state = guest::deref(c->x[1] + layout::kObstructorStateRegisters);
                const uint32_t index = guest::rd<uint32_t>(object + layout::kObstructorRegisterIndex);
                if (state && index < 64)
                    bound_target_y = state + layout::kObstructorRegisterRadius +
                                     static_cast<uint64_t>(index + 1) * layout::kObstructorRegisterStride + sizeof(float);
                original_target_y = guest::rd<float>(data + layout::kObstructorTarget + sizeof(float));
            }
        }
    }
    g.original.load(std::memory_order_acquire)(c);
    if (!g.logged.load(std::memory_order_relaxed) && bound_target_y && guest::ok(bound_target_y, sizeof(float)) && !g.logged.exchange(true))
        NXLOG_I("vr", "camera obstruction target Y: %.1f -> %.1f; native source %.1f; authored radius retained",
                static_cast<double>(original_target_y), static_cast<double>(guest::rd<float>(bound_target_y)),
                static_cast<double>(guest::rd<float>(data + layout::kObstructorTarget + sizeof(float))));
}
void attach() {
    if (g.slot || !xr::wanted())
        return;
    const uint64_t slot = g.base + layout::kObstructorBindSlot;
    if (guest::deref(slot) != g.base + layout::kObstructorBind)
        return;
    const auto original = fn_lookup(g.base + layout::kObstructorBind);
    if (!original)
        return;
    g.slot = slot;
    g.original_address = g.base + layout::kObstructorBind;
    g.original.store(original, std::memory_order_release);
    g.thunk = hle_register("pkp_vr_obstruction_bind", bind);
    guest::wr<uint64_t>(slot, g.thunk);
    NXLOG_I("vr", "first-person camera obstruction binder attached");
}
void install(const FeatureInstall& in) { g.base = in.base; }
void game_frame(::Ctx*) {
    attach();
    g.active.store(vr_camera::first_person_active(), std::memory_order_relaxed);
}
void remove() {
    g.active = false;
    if (g.slot && guest::deref(g.slot) == g.thunk)
        guest::wr<uint64_t>(g.slot, g.original_address);
    g.slot = g.original_address = g.thunk = 0;
    g.logged = false;
}
} // namespace
const Feature kVrObstructionFeature = {.name = "vr_obstruction", .install = &install, .remove = &remove, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
