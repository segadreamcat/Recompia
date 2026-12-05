// SPDX-License-Identifier: GPL-3.0-or-later
// PokopiaVR: OpenXR head-mounted display output, the game-facing half (no Vulkan types here; the graphics half is src/gfx/xr/xr_vk.h).
//
// The game renders alternate eyes. A dedicated headset frame loop submits the latest complete pair at the headset's cadence,
// retaining the exact pose used to render each image. Neither game nor render thread waits for xrWaitFrame. Images are handed
// back to OpenXR only after their graphics commands have actually been submitted to Vulkan.
//
// Configuration ([vr], read once):
//   enabled = 0          1: start an OpenXR session
//   world_scale = 100    game world units per metre of head movement (a block is 100 units)
//   head_height = 120    world units above the player's position
//   mirror_x = 0         1: mirror the headset's left and right (if the eyes come out swapped: the game's world turns out left-handed)
//   panel_distance = 2.5 metres to the flat panel that shows the title and menus (outside the world)
//   panel_width = 3.2    its width in metres
//   loader =             the OpenXR loader to load (default openxr_loader.dll next to the exe, then the system's)
#pragma once
#include <cstdint>

namespace nxrt::xr {

// [vr] enabled and a session that has been created (it may not be running yet: the headset may be off or another app may be in front).
bool active();
// [vr] enabled (whether or not a headset answered): for settings that must be chosen before the session exists.
bool wanted();
// The session is running and the headset shows this app's frames: the camera module should place the eyes.
bool running();

// One eye of the OpenXR frame in progress, in the LOCAL reference space (metres; +Y up, -Z forward; recentred by the headset's own recenter).
struct EyeView {
    bool valid = false;
    uint64_t frame = 0, reference_epoch = 0;
    float center[3] = {};
    int eye = -1;                       // 0 left, 1 right, 2 auxiliary camera
    float pos[3] = {};
    float quat[4] = {0, 0, 0, 1};       // x, y, z, w
    float tan_left = -1, tan_right = 1, tan_up = 1, tan_down = -1;   // the eye's field of view as tangents (left and down negative)
};
// Camera update: stereo eyes share one tracking snapshot. An enabled auxiliary camera returns eye 2 between complete pairs.
EyeView eye_view();
// Right controller aim pose from the same tracking snapshot; invalid when tracking is unavailable.
EyeView hand_aim();
struct HandView { EyeView aim, grip; float trigger = 0, squeeze = 0; };
// Latest controller tracking in LOCAL metres. Grip poses orient held objects; aim poses orient pointing rays.
// Head/hand frame identifies a tracking snapshot; eye_view() assigns rendered stereo-pair IDs separately.
HandView hand_view(int hand);
EyeView head_view();
// Short controller feedback, queued to the headset thread; amplitude 0..1 and duration at most 250 ms.
void haptic(int hand, float amplitude, float seconds);
// A brief virtual pad press and input capture for an application's spatial controls. A zero mask releases capture.
void spatial_input(uint64_t buttons, uint64_t capture, uint64_t until_ns);
// picture -1 selects a filtered matte fabric weave using the vertex UVs.
struct SpatialVertex { float pos[3], color[4], uv[2]; float picture = 0; };
struct SpatialScene {
    static constexpr uint32_t kMaxVertices = 16380;   // two gloves (~10200) plus the wrist display and vine
    SpatialVertex vertices[kMaxVertices];
    uint32_t count = 0;
    bool external_picture = false; // picture 1 uses the latest auxiliary camera image
    // Optional live picture regions, normalised top-left rects (x, y, w, h) of the presented image: [0..3] for vertices with picture 1,
    // [4..7] for picture 2. Picture 2 shows only the pixels the game's 2D changed over the region's background (ui_layer region 1), so an
    // empty HUD box draws nothing. Vertex UVs are 0..1 within the picture.
    float picture_rect[8] = {};
    // Native world-attached labels that stay in the eye image instead of being lifted with the HUD.
    static constexpr uint32_t kMaxPreservedRegions = 8;
    uint32_t preserved_count = 0;
    float preserved[kMaxPreservedRegions][4] = {};
};
// Reference-space geometry, latched once per stereo pair. Empty clears it; source texture extraction stays on the GPU.
void set_spatial_scene(const SpatialScene& scene);

// Image metadata is matched to the camera uniforms consumed by the scene draw. Presents never advance the camera eye.
struct Tag {
    int eye = -1;                       // -1: not a VR frame
    uint64_t frame = 0;                 // the rendered camera pair (1, 2, ...)
    EyeView view;                       // exact raw reference-space pose used by this image
    bool picture = false; // auxiliary view, never a headset eye
    bool world = false;                 // the camera module placed this eye in the world (else: a menu or the title, shown on a flat panel)
    bool fov_ok = false;                // fov holds the field of view the picture was really rendered with (tangents: left, right, up, down)
    float fov[4] = {};
};
Tag game_present();
// The game camera module identifies whether its world camera is active, independently of how often that camera updates.
void set_world_active(bool active);
// The camera module placed this exact eye; metadata stays valid until the next camera update or mode change.
void note_world_view(const EyeView& view);
// The game thread: the field of view this frame's picture was rendered with, read back from the projection (tangents, left and down
// negative). The compositor gets this one, so the picture matches even when the projection could not be set to the headset's own.
void note_rendered_fov(float tan_left, float tan_right, float tan_up, float tan_down);
// Register the completed source camera. The renderer matches its actual uniforms instead of assuming a fixed frame delay.
void note_rendered_camera(const float view[16], const float view_projection[16]);

// Controllers, as Switch pad input (nxrt/input_source.h NpadButton bits; sticks -32767..32767, +Y up). All zero while not running.
struct Pad {
    bool active = false;
    uint64_t buttons = 0;
    int32_t lx = 0, ly = 0, rx = 0, ry = 0;
};
Pad pad();
uint64_t raw_buttons();
// Optional application commands from controller shortcuts, consumed by the game on its own frame thread.
enum Command : uint32_t { kTogglePerspective = 1, kScreenshot = 2, kRightStickTap = 4 };
void set_shortcuts_enabled(bool enabled);
// Rotate movement sticks by the physical head facing while the world camera is active.
void set_head_steering(bool enabled);
// Show native panel images on a held screen over the last world pair. -1 restores ordinary presentation.
void attach_panel(int hand, float width);
// Contrast-adaptive sharpening of world eye images before headset handoff; 0 disables it.
void set_sharpness(float amount);
void set_foveation(bool enabled);
// Target complete stereo pairs per second, rounded to runtime display ticks; zero disables pacing.
void set_pair_rate(uint32_t rate);
bool foveation_enabled();
// Sample an auxiliary application camera after completed stereo pairs, at most 8 Hz.
void set_picture_camera(bool enabled);
// Save the next auxiliary camera image; requests force a fresh image.
bool request_picture_shot(const char* png_path);
// Cancel an auxiliary request that has not yet reached the GPU.
bool cancel_picture_shot();
uint32_t take_commands();
// A PNG of exactly what the headset shows the left eye (the game picture with the hands, watch and other spatial pieces drawn in, cropped
// to the lens's visible region). Any thread; the next world-mode eye image is copied and written on a worker. False when one is pending.
// eye_shot_state: 0 none pending, 1 pending, 2 written, 3 failed or not taken (no world-mode eye within a second: a menu or the title).
bool request_eye_shot(const char* png_path);
int eye_shot_state();

// [vr] settings the camera module reads.
float world_scale();
float head_height();
bool mirror_x();
float panel_distance();
float panel_width();

}  // namespace nxrt::xr
