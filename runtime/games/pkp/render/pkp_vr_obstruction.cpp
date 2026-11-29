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
#include <vector>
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
// Distance fading is computed on the CPU before material selection. A shader-only
// cutout fix cannot recover objects already omitted at zero opacity.
struct FadeOwner {
    uint64_t object, model;
    uint32_t id;
    float intensity;
};
std::vector<FadeOwner> fades;
uint64_t fade_pool = 0;
bool fade_applied = false, fade_logged = false;
uint64_t render_pool() {
    const uint64_t root = guest::deref(guest::deref(g.base + layout::kRenderManagerGot));
    return root ? root + layout::kRenderObjects : 0;
}
void restore_fades() {
    // A new pool belongs to another scene. Never write into its retired allocation.
    if (fade_pool && render_pool() == fade_pool) {
        for (const auto& owner : fades) {
            if (!guest::ok(owner.object, layout::kRenderObjectBytes))
                continue;
            if (guest::rd<uint32_t>(owner.object + layout::kRenderObjectId) == owner.id &&
                guest::rd<uint64_t>(owner.object + layout::kRenderObjectModel) == owner.model &&
                (guest::rd<uint32_t>(owner.object + layout::kRenderObjectFlags) & 2) &&
                guest::rd<float>(owner.object + layout::kRenderCameraFade) == -1.f)
                guest::wr<float>(owner.object + layout::kRenderCameraFade, owner.intensity);
        }
    }
    fades.clear();
    fade_pool = 0;
    fade_applied = false;
}
int camera_ready(::Ctx* c, uint64_t, void*) {
    if (!vr_camera::first_person_active()) {
        restore_fades();
        return 0;
    }
    if (fade_applied || !vr_camera::owns_projection(c->x[20]))
        return 0;
    const uint64_t pool = render_pool();
    if (!guest::ok(pool, layout::kRenderObjectCount * layout::kRenderObjectBytes))
        return 0;
    fade_pool = pool;
    fade_applied = true;
    for (size_t i = 0; i < layout::kRenderObjectCount; ++i) {
        const uint64_t object = pool + i * layout::kRenderObjectBytes;
        if (!(guest::rd<uint32_t>(object + layout::kRenderObjectFlags) & 2))
            continue;
        const uint32_t id = guest::rd<uint32_t>(object + layout::kRenderObjectId);
        const float intensity = guest::rd<float>(object + layout::kRenderCameraFade);
        if (id == ~0u || !std::isfinite(intensity) || intensity < 0)
            continue;
        fades.push_back({object, guest::rd<uint64_t>(object + layout::kRenderObjectModel), id, intensity});
        // Native negative sentinel bypasses ONLY view 0's camera-distance factor.
        // Authored opacity (+f8), visibility reasons and view 1 remain untouched.
        guest::wr<float>(object + layout::kRenderCameraFade, -1.f);
    }
    if (!fades.empty() && !fade_logged) {
        NXLOG_I("vr", "first-person distance fading bypassed for %zu render objects; native opacity and visibility retained", fades.size());
        fade_logged = true;
    }
    return 0;
}
void install(const FeatureInstall& in) {
    g.base = in.base;
    fades.reserve(512);
    in.hooks.add_mid(in.base + layout::kRenderCameraSubmit, &camera_ready);
}
void game_frame(::Ctx*) {
    // Return the native values before its simulation updates fade timers/requests.
    // Override only after camera submission, before CPU opacity/material selection.
    restore_fades();
    attach();
    g.active.store(vr_camera::first_person_active(), std::memory_order_relaxed);
}
void remove() {
    restore_fades();
    fade_logged = false;
    g.active = false;
    if (g.slot && guest::deref(g.slot) == g.thunk)
        guest::wr<uint64_t>(g.slot, g.original_address);
    g.slot = g.original_address = g.thunk = 0;
    g.logged = false;
}
} // namespace
const Feature kVrObstructionFeature = {.name = "vr_obstruction", .install = &install, .remove = &remove, .game_frame = &game_frame};
} // namespace nxrt::games::pkp
