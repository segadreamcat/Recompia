// SPDX-License-Identifier: GPL-3.0-or-later
// The Pokédex settings page uses the same live keys as the native Settings screen.
#include "ui/pkp_vr_menu.h"
#include "core/pkp_settings.h"
#include "input/pkp_vr_breath.h"
#include "input/pkp_vr_device_pose.h"
#include "nxrt/notices.h"
#include "ui/pkp_vr_widgets.h"
#include <algorithm>
#include <cstdio>
namespace nxrt::games::pkp::vr_menu {
namespace {
using settings::Key;
struct Row {
    const char* name;
    Key key;
    double step = 1;
    int action = 0;
};
struct Page {
    const char* name;
    Row rows[6];
    int count = 6;
};
constexpr Key action = Key::Count;
constexpr Page pages[] = {{"INTERACTIONS",
                           {{"TWO HAND FOOD", Key::VrTwoHandItems},
                            {"PHYSICAL PLANTING", Key::VrPhysicalPlanting},
                            {"CONTROLLER BUILD", Key::VrControllerBuilding},
                            {"TOUCH DIALOGUE", Key::VrTouchDialogue},
                            {"TARGET HAPTICS", Key::VrTargetHaptics},
                            {"WATCH RECENTER", Key::VrWatchRecenter}}},
                          {"MOVES",
                           {{"PHYSICAL MOVES", Key::VrWhipCast},
                            {"CLICK GRIP TOOLS", Key::VrGripToggle},
                            {"TARGET MARKER", Key::VrTargetMarker},
                            {"BREATH INHALE", Key::VrBreathInhale},
                            {"BREATH SENSITIVITY", Key::VrBreathSensitivity, .1},
                            {"PHYSICAL FOOD", Key::VrHandFeeding}}},
                          {"DEVICES",
                           {{"POCKET POKEDEX", Key::VrPocketDex},
                            {"SHOULDER BAG", Key::VrBackpack},
                            {"WRIST DISPLAY", Key::VrWrist},
                            {"TRACKED HANDS", Key::VrHands},
                            {"EXPRESSIVE HANDS", Key::VrExpressiveHands},
                            {"SAVED HOLDS", Key::VrCustomGrips}}},
                          {"FEEDBACK",
                           {{"PETTING RUMBLE", Key::VrPetting},
                            {"PETTING HEARTS", Key::VrPetReactions},
                            {"MIC STATUS", Key::VrMicStatus},
                            {"CONTACT STRENGTH", Key::VrHapticStrength, .1},
                            {"FLOATING HUD", Key::VrFloatingHud},
                            {"HUD SIZE", Key::VrHudScale, .05}}},
                          {"COMFORT",
                           {{"FIRST PERSON", Key::VrFirstPerson},
                            {"EYE HEIGHT", Key::VrEyeHeight, .05},
                            {"SWIM HEIGHT", Key::VrSwimHeight, .05},
                            {"SWIM FORWARD", Key::VrSwimForward, .05},
                            {"READING PANEL", Key::VrAutoReading}},
                           5},
                          {"MOVEMENT", {{"HEAD STEERING", Key::VrHeadSteering}, {"TURN SPEED", Key::VrTurnSpeed, .25}}, 2},
                          {"PERFORMANCE",
                           {{"72HZ SPACEWARP", Key::VrHalfRatePacing},
                            {"FIXED FOVEATION", Key::VrFoveated},
                            {"SHARPNESS", Key::VrSharpness, .05},
                            {"VR SHORTCUTS", Key::VrShortcuts}},
                           4},
                          {"DEVICE HOLDS",
                           {{"SAVE BAG HOLD", action, 1, 1},
                            {"RESET BAG HOLD", action, 1, 2},
                            {"SAVE DEX HOLD", action, 1, 3},
                            {"RESET DEX HOLD", action, 1, 4},
                            {"SAVE CAMERA HOLD", action, 1, 5},
                            {"RESET CAMERA HOLD", action, 1, 6}}}};
struct State {
    bool active = false;
    size_t page = 0;
} g;
} // namespace
bool active() { return g.active; }
void set_active(bool value) { g.active = value; }
void tap(float u, float v) {
    if (!g.active || u < 0 || u > 1 || v < 0 || v > 1)
        return;
    if (v < .16f) {
        if (u < .23f)
            g.page = (g.page + std::size(pages) - 1) % std::size(pages);
        else if (u > .77f)
            g.page = (g.page + 1) % std::size(pages);
        return;
    }
    if (v < .21f || v >= .87f)
        return;
    const int row = std::clamp(static_cast<int>((v - .21f) / .11f), 0, 5);
    if (row >= pages[g.page].count)
        return;
    const auto& r = pages[g.page].rows[row];
    if (r.action) {
        const auto device = static_cast<vr_device_pose::Device>((r.action - 1) / 2);
        if (r.action & 1) {
            vr_device_pose::arm(device);
            g.active = false;
        } else if (vr_device_pose::reset(device))
            notices::post("vr-grip", "Default hold restored for both hands.", 3);
        return;
    }
    const auto& sp = settings::spec(r.key);
    bool saved = false;
    if (sp.type == settings::Type::Bool)
        saved = settings::set_bool(r.key, !settings::get_bool(r.key));
    else
        saved = settings::set_double(r.key, std::clamp(settings::get_double(r.key) + (u < .5f ? -r.step : r.step), sp.lo, sp.hi));
    if (!saved)
        notices::post("vr-settings", "Setting changed for this session but could not be saved.", 4);
    if (r.key == Key::VrHalfRatePacing && settings::get_bool(r.key))
        notices::post("vr-settings", "Use 72 Hz and enable Spacewarp in Virtual Desktop separately.", 6);
}
void draw(xr::SpatialScene& scene, const spatial::RigidPose& p, float width, float height) {
    if (!g.active)
        return;
    using namespace spatial;
    MeshWriter w(scene);
    const auto at = [&](float u, float v) {
        return p.origin + p.right * ((u - .5f) * width) + p.up * ((.5f - v) * height) + p.normal * .003f;
    };
    w.quad(p.origin, p.right, p.up, width, height, {.012f, .022f, .035f});
    const float pixel = std::min(width / 145.f, height / 100.f);
    vr_widgets::text(scene, at(.03f, .04f), p.right, p.up, pixel, "<", {.2f, .8f, 1});
    vr_widgets::text(scene, at(.18f, .04f), p.right, p.up, pixel, pages[g.page].name);
    vr_widgets::text(scene, at(.91f, .04f), p.right, p.up, pixel, ">", {.2f, .8f, 1});
    for (int i = 0; i < pages[g.page].count; ++i) {
        const auto& r = pages[g.page].rows[i];
        const float v = .21f + i * .11f;
        Vec3 color{.82f, .88f, .94f};
        char value[24] = {};
        if (r.action)
            std::snprintf(value, sizeof(value), "> ");
        else if (settings::spec(r.key).type == settings::Type::Bool) {
            const bool on = settings::get_bool(r.key);
            std::snprintf(value, sizeof(value), "%s", on ? "ON" : "OFF");
            color = on ? Vec3{.32f, 1, .62f} : Vec3{.6f, .65f, .7f};
        } else
            std::snprintf(value, sizeof(value), "%.2f", settings::get_double(r.key));
        w.quad(at(.5f, v + .043f) - p.normal * .001f, p.right, p.up, width * .96f, height * .095f, {.032f, .052f, .073f});
        vr_widgets::text(scene, at(.035f, v + .015f), p.right, p.up, pixel * .8f, r.name, color);
        vr_widgets::text(scene, at(.78f, v + .015f), p.right, p.up, pixel * .8f, value, color);
    }
    vr_widgets::text(scene, at(.025f, .9f), p.right, p.up, pixel * .72f, "TAP TOGGLE / LEFT - RIGHT +", {.45f, .75f, .9f});
    vr_widgets::text(scene, at(.025f, .96f), p.right, p.up, pixel * .65f, vr_breath::status().label, {.6f, .85f, .7f});
}
} // namespace nxrt::games::pkp::vr_menu
