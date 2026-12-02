// Pseudo Scaler 86 - OpenXR session: the two eye pictures as world-locked
// quad layers (one visible to each eye), controller input and vibration.
//
// Quad layers are composited by the headset's runtime at the display rate
// with its own reprojection, so the screen stays steady and sharp even when
// a game frame is late.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "video/image.h"
#include "vr/vr_input.h"
#include "vr/xr_platform.h"

namespace vp::vr {

// Where xrGetInstanceProcAddr comes from (xr_loader.cpp)
PFN_xrGetInstanceProcAddr load_openxr(std::string& err);
#if defined(__ANDROID__)
void set_android_context(void* vm, void* activity);   // before create_instance
#endif

class XrRuntime {
public:
    ~XrRuntime();

    // android_info: XrInstanceCreateInfoAndroidKHR on Android, else null
    bool create_instance(const char* app_name, const void* android_info, std::string& err);
    // Graphics API version the runtime wants (call before making the context
    // current is fine; returns min / max as XR_MAKE_VERSION).
    bool graphics_requirements(uint64_t& min_ver, uint64_t& max_ver, std::string& err);
    // binding: XrGraphicsBindingOpenGLWin32KHR / XrGraphicsBindingOpenGLESAndroidKHR
    bool create_session(const void* binding, std::string& err);

    void poll_events();
    bool session_running() const { return running_; }
    bool focused() const { return state_ == XR_SESSION_STATE_FOCUSED; }
    bool exit_requested() const { return exit_; }
    void request_exit();
    bool reference_changed() { const bool r = ref_changed_; ref_changed_ = false; return r; }

    // Waits for the next display frame and reads the controllers.
    bool begin_frame(ControllerState& cs);
    // Puts a new picture for an eye into its swapchain (only when it changed).
    void upload(int eye, const Image& img);
    // Shows both eyes' quads (when show and both have a picture) and ends the frame.
    void end_frame(const Pose& screen, float width_m, float height_m, bool show);
    void haptics(const float amp[2]);

    std::string runtime_name() const { return runtime_name_; }
    std::string system_name() const { return system_name_; }

private:
    bool load_functions(std::string& err);
    bool make_actions(std::string& err);
    XrPath path(const char* s);
    bool check(XrResult r, const char* what, std::string* err = nullptr);
    void destroy_swapchain(int eye);

    PFN_xrGetInstanceProcAddr gipa_ = nullptr;
#define VP_XR_FN(name) PFN_##name name = nullptr;
#include "vr/xr_functions.inc"
#undef VP_XR_FN

    XrInstance instance_ = XR_NULL_HANDLE;
    XrSystemId system_ = XR_NULL_SYSTEM_ID;
    XrSession session_ = XR_NULL_HANDLE;
    XrSpace local_ = XR_NULL_HANDLE, view_ = XR_NULL_HANDLE;
    XrSessionState state_ = XR_SESSION_STATE_UNKNOWN;
    bool running_ = false, exit_ = false, ref_changed_ = false;
    XrFrameState frame_{XR_TYPE_FRAME_STATE};
    bool in_frame_ = false;
    std::string runtime_name_, system_name_;
    bool perf_ext_ = false;

    struct Chain {
        XrSwapchain sc = XR_NULL_HANDLE;
        int w = 0, h = 0;
        std::vector<uint32_t> images;   // GL texture names
        bool has_image = false;
    } chain_[2];
    int64_t format_ = 0;

    // input
    XrActionSet set_ = XR_NULL_HANDLE;
    XrAction a_pose_ = XR_NULL_HANDLE, a_trigger_ = XR_NULL_HANDLE, a_squeeze_ = XR_NULL_HANDLE, a_stick_ = XR_NULL_HANDLE,
             a_stick_click_ = XR_NULL_HANDLE, a_lower_ = XR_NULL_HANDLE, a_upper_ = XR_NULL_HANDLE, a_menu_ = XR_NULL_HANDLE,
             a_haptic_ = XR_NULL_HANDLE;
    XrPath hand_path_[2] = {XR_NULL_PATH, XR_NULL_PATH};
    XrSpace grip_space_[2] = {XR_NULL_HANDLE, XR_NULL_HANDLE};
    float last_amp_[2] = {0, 0};
};

} // namespace vp::vr
