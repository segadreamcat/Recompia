// SPDX-License-Identifier: GPL-3.0-or-later
// OpenXR implementation state. Tracking and game-camera snapshots use gm; published images and session transitions use fm.
#pragma once
#include "xr/xr_vk.h"
#include <atomic>
#include <memory>
#include "extras/fsr1_spatial.h"
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#define XR_NO_PROTOTYPES 1
#define XR_USE_GRAPHICS_API_VULKAN 1
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
namespace nxrt::xr::detail {
inline constexpr const char* kTag = "vr";
struct Fns {
    PFN_xrGetInstanceProcAddr GetInstanceProcAddr = nullptr;
    PFN_xrEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties = nullptr;
    PFN_xrCreateInstance CreateInstance = nullptr;
    PFN_xrDestroyInstance DestroyInstance = nullptr;
    PFN_xrGetSystem GetSystem = nullptr;
    PFN_xrGetSystemProperties GetSystemProperties = nullptr;
    PFN_xrEnumerateViewConfigurationViews EnumerateViewConfigurationViews = nullptr;
    PFN_xrCreateSession CreateSession = nullptr;
    PFN_xrDestroySession DestroySession = nullptr;
    PFN_xrBeginSession BeginSession = nullptr;
    PFN_xrEndSession EndSession = nullptr;
    PFN_xrPollEvent PollEvent = nullptr;
    PFN_xrCreateReferenceSpace CreateReferenceSpace = nullptr;
    PFN_xrCreateActionSpace CreateActionSpace = nullptr;
    PFN_xrLocateSpace LocateSpace = nullptr;
    PFN_xrWaitFrame WaitFrame = nullptr;
    PFN_xrBeginFrame BeginFrame = nullptr;
    PFN_xrEndFrame EndFrame = nullptr;
    PFN_xrLocateViews LocateViews = nullptr;
    PFN_xrEnumerateSwapchainFormats EnumerateSwapchainFormats = nullptr;
    PFN_xrCreateSwapchain CreateSwapchain = nullptr;
    PFN_xrDestroySwapchain DestroySwapchain = nullptr;
    PFN_xrEnumerateSwapchainImages EnumerateSwapchainImages = nullptr;
    PFN_xrAcquireSwapchainImage AcquireSwapchainImage = nullptr;
    PFN_xrWaitSwapchainImage WaitSwapchainImage = nullptr;
    PFN_xrReleaseSwapchainImage ReleaseSwapchainImage = nullptr;
    PFN_xrStringToPath StringToPath = nullptr;
    PFN_xrCreateActionSet CreateActionSet = nullptr;
    PFN_xrCreateAction CreateAction = nullptr;
    PFN_xrSuggestInteractionProfileBindings SuggestInteractionProfileBindings = nullptr;
    PFN_xrAttachSessionActionSets AttachSessionActionSets = nullptr;
    PFN_xrSyncActions SyncActions = nullptr;
    PFN_xrGetActionStateBoolean GetActionStateBoolean = nullptr;
    PFN_xrGetActionStateFloat GetActionStateFloat = nullptr;
    PFN_xrGetActionStateVector2f GetActionStateVector2f = nullptr;
    PFN_xrGetActionStatePose GetActionStatePose = nullptr;
    PFN_xrDestroySpace DestroySpace = nullptr;
    PFN_xrDestroyActionSet DestroyActionSet = nullptr;
    PFN_xrRequestExitSession RequestExitSession = nullptr;
    PFN_xrApplyHapticFeedback ApplyHapticFeedback = nullptr;
    PFN_xrGetVulkanInstanceExtensionsKHR GetVulkanInstanceExtensionsKHR = nullptr;
    PFN_xrGetVulkanDeviceExtensionsKHR GetVulkanDeviceExtensionsKHR = nullptr;
    PFN_xrGetVulkanGraphicsDeviceKHR GetVulkanGraphicsDeviceKHR = nullptr;
    PFN_xrGetVulkanGraphicsRequirementsKHR GetVulkanGraphicsRequirementsKHR = nullptr;
};

// ---- the controllers --------------------------------------------------------------------------------------------------------------
enum ActBool { kA, kB, kX, kY, kMenu, kLClick, kRClick, kBoolCount };
enum ActFloat { kLTrig, kRTrig, kLGrip, kRGrip, kFloatCount };
enum ActVec { kLStick, kRStick, kVecCount };


struct Swap {
    XrSwapchain sc = XR_NULL_HANDLE;
    std::vector<XrSwapchainImageVulkanKHR> images;
    uint32_t w = 0, h = 0;
};
enum class ImageState { Free, Writing, Ready, Reading };
struct StageImage {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t w = 0, h = 0;
};
struct Stage {
    ImageState state = ImageState::Free;
    StageImage image[2];
    Tag tags[2];
    bool written[2] = {}, world = false, overlay = false;
    uint64_t frame = 0, ready_value = 0, consumed_value = 0;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer command = VK_NULL_HANDLE;
};
struct State {
    bool wanted = false;
    std::atomic<bool> failed{false}, running{false}, session_begun{false}, exiting{false}, stop{false};
    void* lib = nullptr;
    Fns f;
    XrInstance instance = XR_NULL_HANDLE;
    XrSystemId system = XR_NULL_SYSTEM_ID;
    XrSession session = XR_NULL_HANDLE;
    XrSpace local = XR_NULL_HANDLE;
    std::vector<std::string> inst_ext_names, dev_ext_names;
    VkInstance vk_instance = VK_NULL_HANDLE;
    VkPhysicalDevice vk_physical = VK_NULL_HANDLE;
    VkDevice vk_device = VK_NULL_HANDLE;
    std::mutex* vk_queue_mutex = nullptr;
    std::mutex* game_queue_mutex = nullptr;
    std::mutex xr_queue_mutex;
    VkQueue game_queue = VK_NULL_HANDLE, xr_queue = VK_NULL_HANDLE;
    uint32_t queue_family = 0;
    VkSemaphore ready = VK_NULL_HANDLE, consumed = VK_NULL_HANDLE;
    uint64_t ready_counter = 0, consumed_counter = 0;
    int64_t sc_format = 0;
    XrSessionState session_state = XR_SESSION_STATE_UNKNOWN;
    std::thread pump;
    XrActionSet set = XR_NULL_HANDLE;
    XrAction act_bool[kBoolCount] = {};
    XrAction act_float[kFloatCount] = {};
    XrAction act_vec[kVecCount] = {};
    XrAction aim[2] = {};
    XrSpace aim_space[2] = {};
    XrAction grip[2] = {}, vibration[2] = {};
    std::atomic<float> haptic_amplitude[2]{}, haptic_seconds[2]{};
    XrSpace grip_space[2] = {};
    std::atomic<float> triggers[2]{}, squeezes[2]{};
    std::atomic<uint64_t> spatial_buttons{0}, spatial_capture{0}, spatial_until{0};
    bool actions_ready = false;
    std::atomic<float> sharpness{0.f};
    std::atomic<bool> foveation{false};
    std::unique_ptr<extras::Fsr1Spatial> sharpener; // game render queue only
    bool sharpener_tried = false, sharpener_logged = false;
    uint32_t logged_eye_w = 0, logged_eye_h = 0;
    std::atomic<bool> shortcuts_enabled{true};
    std::atomic<bool> head_steering{true};
    std::atomic<bool> spatial_panel{false};
    std::atomic<uint64_t> spatial_panel_since{0};
    int panel_hand = -1;
    float held_panel_width = .45f;
    uint64_t panel_attach_ns = 0;
    std::atomic<uint32_t> commands{0};
    bool left_click_was = false, right_click_was = false, left_click_used = false, right_click_used = false;
    uint64_t left_click_ns = 0, right_click_ns = 0;
    std::atomic<uint64_t> pad_buttons{0};
    std::atomic<int32_t> pad_lx{0}, pad_ly{0}, pad_rx{0}, pad_ry{0};

    std::mutex gm;
    EyeView tracking[2], hands[2], grips[2], cur_views[2], cur_hands[2];
    uint64_t reference_epoch = 0, panel_epoch = 0;
    XrTime recenter_time = 0;
    struct CameraTag { Tag tag; float view[16] = {}, vp[16] = {}; };
    static constexpr int kCameraHistory = 128;
    CameraTag cameras[kCameraHistory];
    uint64_t camera_sequence = 0;
    int cur_eye = -1;
    uint64_t next_id = 0;
    Tag camera;
    std::atomic<bool> world_mode{false};

    // fm protects only the three-slot CPU handoff. It is never held during an OpenXR call or a GPU wait.
    std::mutex fm;
    static constexpr int kStages = 3;
    Stage stages[kStages];
    int writing_stage = -1, capture_stage = -1, capture_eye = -1;
    Tag capture_tag;
    uint64_t captured_frame = 0;

    // Headset-thread state; the render thread never acquires an OpenXR swapchain or accesses its VkQueue.
    Swap swap[2], panel, overlay_swap[2];
    uint64_t overlay_ns = 0;
    Tag overlay_tags[2];
    int published_pair = -1;
    uint64_t published_ns = 0, panel_ns = 0;
    Tag published_tags[2];
    uint64_t pairs_published = 0, frames_ended = 0;

};
State& s();
bool ok(XrResult r, const char* what);
void give_up(const char* why);
bool make_actions();
void read_actions();
void clear_pad();
EyeView to_eye(const XrView& v, int eye);
void frame_loop();
void destroy_images();
bool create_transport();
void transport_frame();
} // namespace nxrt::xr::detail
