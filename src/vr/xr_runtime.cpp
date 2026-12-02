#include <vector>
#include <string>
#include <cstdint>
#include "vr/xr_runtime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/log.h"

namespace vp::vr {

namespace {
Pose to_pose(const XrPosef& p)
{
    Pose o;
    o.orientation = {p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w};
    o.position = {p.position.x, p.position.y, p.position.z};
    return o;
}
XrPosef from_pose(const Pose& p)
{
    XrPosef o;
    o.orientation = {p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w};
    o.position = {p.position.x, p.position.y, p.position.z};
    return o;
}
} // namespace

XrRuntime::~XrRuntime()
{
    for (int e = 0; e < 2; ++e) destroy_swapchain(e);
    for (auto& s : grip_space_) if (s && xrDestroySpace) xrDestroySpace(s);
    if (set_ && xrDestroyActionSet) xrDestroyActionSet(set_);
    if (view_ && xrDestroySpace) xrDestroySpace(view_);
    if (local_ && xrDestroySpace) xrDestroySpace(local_);
    if (session_ && xrDestroySession) xrDestroySession(session_);
    if (instance_ && xrDestroyInstance) xrDestroyInstance(instance_);
}

bool XrRuntime::check(XrResult r, const char* what, std::string* err)
{
    if (XR_SUCCEEDED(r)) return true;
    char buf[XR_MAX_RESULT_STRING_SIZE] = "";
    if (instance_ && xrResultToString) xrResultToString(instance_, r, buf);
    else std::snprintf(buf, sizeof buf, "%d", int(r));
    VP_ERROR("OpenXR: %s failed: %s", what, buf);
    if (err) *err = std::string(what) + " failed: " + buf;
    return false;
}

XrPath XrRuntime::path(const char* s)
{
    XrPath p = XR_NULL_PATH;
    xrStringToPath(instance_, s, &p);
    return p;
}

bool XrRuntime::create_instance(const char* app_name, const void* android_info, std::string& err)
{
    gipa_ = load_openxr(err);
    if (!gipa_) return false;
    PFN_xrEnumerateInstanceExtensionProperties enum_ext = nullptr;
    PFN_xrCreateInstance create = nullptr;
    gipa_(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", reinterpret_cast<PFN_xrVoidFunction*>(&enum_ext));
    gipa_(XR_NULL_HANDLE, "xrCreateInstance", reinterpret_cast<PFN_xrVoidFunction*>(&create));
    if (!enum_ext || !create) { err = "the OpenXR runtime does not export xrCreateInstance"; return false; }

    uint32_t n = 0;
    enum_ext(nullptr, 0, &n, nullptr);
    std::vector<XrExtensionProperties> props(n, {XR_TYPE_EXTENSION_PROPERTIES});
    enum_ext(nullptr, n, &n, props.data());
    auto has = [&](const char* name) {
        for (auto& p : props) if (std::strcmp(p.extensionName, name) == 0) return true;
        return false;
    };
    std::vector<const char*> exts;
#if defined(XR_USE_GRAPHICS_API_OPENGL)
    const char* gfx = XR_KHR_OPENGL_ENABLE_EXTENSION_NAME;
#elif defined(XR_USE_GRAPHICS_API_OPENGL_ES)
    const char* gfx = XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME;
#else
    const char* gfx = nullptr;
#endif
    if (gfx) {
        if (!has(gfx)) { err = std::string("the OpenXR runtime has no ") + gfx + " (OpenGL) support"; return false; }
        exts.push_back(gfx);
    }
#if defined(XR_USE_PLATFORM_ANDROID)
    exts.push_back(XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME);
#endif
    // CPU / GPU levels (Quest): the emulation wants the CPU, the quads hardly use the GPU
    perf_ext_ = has(XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME);
    if (perf_ext_) exts.push_back(XR_EXT_PERFORMANCE_SETTINGS_EXTENSION_NAME);

    XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
    ci.next = android_info;
    std::snprintf(ci.applicationInfo.applicationName, XR_MAX_APPLICATION_NAME_SIZE, "%s", app_name);
    ci.applicationInfo.applicationVersion = 1;
    std::snprintf(ci.applicationInfo.engineName, XR_MAX_ENGINE_NAME_SIZE, "Pseudo Scaler 86");
    ci.applicationInfo.engineVersion = 1;
    ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    ci.enabledExtensionCount = uint32_t(exts.size());
    ci.enabledExtensionNames = exts.data();
    if (!check(create(&ci, &instance_), "xrCreateInstance", &err)) return false;
    if (!load_functions(err)) return false;

    XrInstanceProperties ip{XR_TYPE_INSTANCE_PROPERTIES};
    if (XR_SUCCEEDED(xrGetInstanceProperties(instance_, &ip))) {
        char b[160];
        std::snprintf(b, sizeof b, "%s %u.%u.%u", ip.runtimeName, XR_VERSION_MAJOR(ip.runtimeVersion),
                      XR_VERSION_MINOR(ip.runtimeVersion), XR_VERSION_PATCH(ip.runtimeVersion));
        runtime_name_ = b;
    }
    XrSystemGetInfo sgi{XR_TYPE_SYSTEM_GET_INFO};
    sgi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if (!check(xrGetSystem(instance_, &sgi, &system_), "xrGetSystem (is the headset connected?)", &err)) return false;
    XrSystemProperties sp{XR_TYPE_SYSTEM_PROPERTIES};
    if (XR_SUCCEEDED(xrGetSystemProperties(instance_, system_, &sp))) system_name_ = sp.systemName;
    VP_INFO("OpenXR: %s, %s", runtime_name_.c_str(), system_name_.c_str());
    return true;
}

bool XrRuntime::load_functions(std::string& err)
{
#define VP_XR_FN(name)                                                                          \
    if (XR_FAILED(gipa_(instance_, #name, reinterpret_cast<PFN_xrVoidFunction*>(&name))) || !name) { \
        err = "OpenXR function " #name " missing";                                              \
        return false;                                                                           \
    }
#include "vr/xr_functions.inc"
#undef VP_XR_FN
    return true;
}

bool XrRuntime::graphics_requirements(uint64_t& min_ver, uint64_t& max_ver, std::string& err)
{
#if defined(XR_USE_GRAPHICS_API_OPENGL)
    XrGraphicsRequirementsOpenGLKHR r{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
    if (!check(xrGetOpenGLGraphicsRequirementsKHR(instance_, system_, &r), "xrGetOpenGLGraphicsRequirementsKHR", &err)) return false;
    min_ver = r.minApiVersionSupported;
    max_ver = r.maxApiVersionSupported;
#elif defined(XR_USE_GRAPHICS_API_OPENGL_ES)
    XrGraphicsRequirementsOpenGLESKHR r{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};
    if (!check(xrGetOpenGLESGraphicsRequirementsKHR(instance_, system_, &r), "xrGetOpenGLESGraphicsRequirementsKHR", &err)) return false;
    min_ver = r.minApiVersionSupported;
    max_ver = r.maxApiVersionSupported;
#else
    min_ver = max_ver = 0;
    (void)err;
#endif
    return true;
}

bool XrRuntime::create_session(const void* binding, std::string& err)
{
    XrSessionCreateInfo ci{XR_TYPE_SESSION_CREATE_INFO};
    ci.next = binding;
    ci.systemId = system_;
    if (!check(xrCreateSession(instance_, &ci, &session_), "xrCreateSession", &err)) return false;

    XrReferenceSpaceCreateInfo rs{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    rs.poseInReferenceSpace.orientation.w = 1.0f;
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    if (!check(xrCreateReferenceSpace(session_, &rs, &local_), "xrCreateReferenceSpace(LOCAL)", &err)) return false;
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    if (!check(xrCreateReferenceSpace(session_, &rs, &view_), "xrCreateReferenceSpace(VIEW)", &err)) return false;

    // swapchain format: sRGB so the game's colours come out as they are
    uint32_t n = 0;
    xrEnumerateSwapchainFormats(session_, 0, &n, nullptr);
    std::vector<int64_t> fmts(n);
    xrEnumerateSwapchainFormats(session_, n, &n, fmts.data());
    format_ = 0;
    for (int64_t want : {int64_t(GL_SRGB8_ALPHA8), int64_t(GL_RGBA8)})
        if (!format_ && std::find(fmts.begin(), fmts.end(), want) != fmts.end()) format_ = want;
    if (!format_) {
        if (fmts.empty()) { err = "the OpenXR runtime offers no swapchain formats"; return false; }
        format_ = fmts[0];
    }
    VP_INFO("OpenXR: swapchain format 0x%llx", static_cast<unsigned long long>(format_));
    if (perf_ext_) {
        PFN_xrPerfSettingsSetPerformanceLevelEXT set_level = nullptr;
        gipa_(instance_, "xrPerfSettingsSetPerformanceLevelEXT", reinterpret_cast<PFN_xrVoidFunction*>(&set_level));
        if (set_level) {
            set_level(session_, XR_PERF_SETTINGS_DOMAIN_CPU_EXT, XR_PERF_SETTINGS_LEVEL_SUSTAINED_HIGH_EXT);
            set_level(session_, XR_PERF_SETTINGS_DOMAIN_GPU_EXT, XR_PERF_SETTINGS_LEVEL_SUSTAINED_LOW_EXT);
        }
    }
    return make_actions(err);
}

bool XrRuntime::make_actions(std::string& err)
{
    XrActionSetCreateInfo si{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::snprintf(si.actionSetName, sizeof si.actionSetName, "driving");
    std::snprintf(si.localizedActionSetName, sizeof si.localizedActionSetName, "Driving");
    if (!check(xrCreateActionSet(instance_, &si, &set_), "xrCreateActionSet", &err)) return false;
    hand_path_[0] = path("/user/hand/left");
    hand_path_[1] = path("/user/hand/right");

    auto action = [&](XrAction& a, const char* name, const char* label, XrActionType type) {
        XrActionCreateInfo ai{XR_TYPE_ACTION_CREATE_INFO};
        ai.actionType = type;
        std::snprintf(ai.actionName, sizeof ai.actionName, "%s", name);
        std::snprintf(ai.localizedActionName, sizeof ai.localizedActionName, "%s", label);
        ai.countSubactionPaths = 2;
        ai.subactionPaths = hand_path_;
        return check(xrCreateAction(set_, &ai, &a), name, &err);
    };
    if (!action(a_pose_, "grip", "Hand pose", XR_ACTION_TYPE_POSE_INPUT) ||
        !action(a_trigger_, "trigger", "Trigger (pedal)", XR_ACTION_TYPE_FLOAT_INPUT) ||
        !action(a_squeeze_, "squeeze", "Grip (gear)", XR_ACTION_TYPE_FLOAT_INPUT) ||
        !action(a_stick_, "stick", "Thumbstick", XR_ACTION_TYPE_VECTOR2F_INPUT) ||
        !action(a_stick_click_, "stick_click", "Thumbstick click", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !action(a_lower_, "button_lower", "A / X", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !action(a_upper_, "button_upper", "B / Y", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !action(a_menu_, "menu", "Menu", XR_ACTION_TYPE_BOOLEAN_INPUT) ||
        !action(a_haptic_, "vibration", "Vibration", XR_ACTION_TYPE_VIBRATION_OUTPUT))
        return false;

    struct B { XrAction a; const char* p; };
    auto suggest = [&](const char* profile, std::initializer_list<B> list) {
        std::vector<XrActionSuggestedBinding> v;
        for (const B& b : list) v.push_back({b.a, path(b.p)});
        XrInteractionProfileSuggestedBinding sb{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        sb.interactionProfile = path(profile);
        sb.countSuggestedBindings = uint32_t(v.size());
        sb.suggestedBindings = v.data();
        const XrResult r = xrSuggestInteractionProfileBindings(instance_, &sb);
        if (XR_FAILED(r)) VP_WARN("OpenXR: bindings for %s not accepted (%d)", profile, int(r));
    };
    suggest("/interaction_profiles/oculus/touch_controller", {
        {a_pose_, "/user/hand/left/input/grip/pose"}, {a_pose_, "/user/hand/right/input/grip/pose"},
        {a_trigger_, "/user/hand/left/input/trigger/value"}, {a_trigger_, "/user/hand/right/input/trigger/value"},
        {a_squeeze_, "/user/hand/left/input/squeeze/value"}, {a_squeeze_, "/user/hand/right/input/squeeze/value"},
        {a_stick_, "/user/hand/left/input/thumbstick"}, {a_stick_, "/user/hand/right/input/thumbstick"},
        {a_stick_click_, "/user/hand/left/input/thumbstick/click"}, {a_stick_click_, "/user/hand/right/input/thumbstick/click"},
        {a_lower_, "/user/hand/left/input/x/click"}, {a_lower_, "/user/hand/right/input/a/click"},
        {a_upper_, "/user/hand/left/input/y/click"}, {a_upper_, "/user/hand/right/input/b/click"},
        {a_menu_, "/user/hand/left/input/menu/click"},
        {a_haptic_, "/user/hand/left/output/haptic"}, {a_haptic_, "/user/hand/right/output/haptic"}});
    suggest("/interaction_profiles/valve/index_controller", {
        {a_pose_, "/user/hand/left/input/grip/pose"}, {a_pose_, "/user/hand/right/input/grip/pose"},
        {a_trigger_, "/user/hand/left/input/trigger/value"}, {a_trigger_, "/user/hand/right/input/trigger/value"},
        {a_squeeze_, "/user/hand/left/input/squeeze/value"}, {a_squeeze_, "/user/hand/right/input/squeeze/value"},
        {a_stick_, "/user/hand/left/input/thumbstick"}, {a_stick_, "/user/hand/right/input/thumbstick"},
        {a_stick_click_, "/user/hand/right/input/thumbstick/click"},
        {a_menu_, "/user/hand/left/input/thumbstick/click"},
        {a_lower_, "/user/hand/left/input/a/click"}, {a_lower_, "/user/hand/right/input/a/click"},
        {a_upper_, "/user/hand/left/input/b/click"}, {a_upper_, "/user/hand/right/input/b/click"},
        {a_haptic_, "/user/hand/left/output/haptic"}, {a_haptic_, "/user/hand/right/output/haptic"}});
    suggest("/interaction_profiles/htc/vive_controller", {
        {a_pose_, "/user/hand/left/input/grip/pose"}, {a_pose_, "/user/hand/right/input/grip/pose"},
        {a_trigger_, "/user/hand/left/input/trigger/value"}, {a_trigger_, "/user/hand/right/input/trigger/value"},
        {a_squeeze_, "/user/hand/left/input/squeeze/click"}, {a_squeeze_, "/user/hand/right/input/squeeze/click"},
        {a_stick_, "/user/hand/left/input/trackpad"}, {a_stick_, "/user/hand/right/input/trackpad"},
        {a_lower_, "/user/hand/right/input/trackpad/click"},
        {a_menu_, "/user/hand/left/input/menu/click"}, {a_upper_, "/user/hand/right/input/menu/click"},
        {a_haptic_, "/user/hand/left/output/haptic"}, {a_haptic_, "/user/hand/right/output/haptic"}});
    suggest("/interaction_profiles/khr/simple_controller", {
        {a_pose_, "/user/hand/left/input/grip/pose"}, {a_pose_, "/user/hand/right/input/grip/pose"},
        {a_trigger_, "/user/hand/left/input/select/click"}, {a_trigger_, "/user/hand/right/input/select/click"},
        {a_menu_, "/user/hand/left/input/menu/click"}, {a_upper_, "/user/hand/right/input/menu/click"},
        {a_haptic_, "/user/hand/left/output/haptic"}, {a_haptic_, "/user/hand/right/output/haptic"}});

    for (int h = 0; h < 2; ++h) {
        XrActionSpaceCreateInfo ai{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        ai.action = a_pose_;
        ai.subactionPath = hand_path_[h];
        ai.poseInActionSpace.orientation.w = 1.0f;
        if (!check(xrCreateActionSpace(session_, &ai, &grip_space_[h]), "xrCreateActionSpace", &err)) return false;
    }
    XrSessionActionSetsAttachInfo at{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    at.countActionSets = 1;
    at.actionSets = &set_;
    return check(xrAttachSessionActionSets(session_, &at), "xrAttachSessionActionSets", &err);
}

void XrRuntime::request_exit()
{
    if (session_ && running_) xrRequestExitSession(session_);
    else exit_ = true;
}

void XrRuntime::poll_events()
{
    for (;;) {
        XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER};
        if (xrPollEvent(instance_, &ev) != XR_SUCCESS) break;
        switch (ev.type) {
        case XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED: {
            const auto& e = *reinterpret_cast<XrEventDataSessionStateChanged*>(&ev);
            state_ = e.state;
            VP_INFO("OpenXR: session state %d", int(state_));
            if (state_ == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
                bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                if (check(xrBeginSession(session_, &bi), "xrBeginSession")) running_ = true;
            } else if (state_ == XR_SESSION_STATE_STOPPING) {
                xrEndSession(session_);
                running_ = false;
            } else if (state_ == XR_SESSION_STATE_EXITING || state_ == XR_SESSION_STATE_LOSS_PENDING) {
                exit_ = true;
                running_ = false;
            }
            break;
        }
        case XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING:
            exit_ = true;
            running_ = false;
            break;
        case XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING:
            ref_changed_ = true;   // the player recentred the headset's view
            break;
        default:
            break;
        }
    }
}

bool XrRuntime::begin_frame(ControllerState& cs)
{
    if (!running_) return false;
    frame_ = XrFrameState{XR_TYPE_FRAME_STATE};
    XrFrameWaitInfo wi{XR_TYPE_FRAME_WAIT_INFO};
    if (!check(xrWaitFrame(session_, &wi, &frame_), "xrWaitFrame")) return false;
    XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};
    if (!check(xrBeginFrame(session_, &bi), "xrBeginFrame")) return false;
    in_frame_ = true;
    const XrTime t = frame_.predictedDisplayTime;

    // head and eye distance
    XrSpaceLocation hl{XR_TYPE_SPACE_LOCATION};
    cs.head_valid = XR_SUCCEEDED(xrLocateSpace(view_, local_, t, &hl)) &&
                    (hl.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) && (hl.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT);
    if (cs.head_valid) cs.head = to_pose(hl.pose);
    XrViewLocateInfo vli{XR_TYPE_VIEW_LOCATE_INFO};
    vli.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    vli.displayTime = t;
    vli.space = local_;
    XrViewState vs{XR_TYPE_VIEW_STATE};
    XrView views[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
    uint32_t nv = 0;
    if (XR_SUCCEEDED(xrLocateViews(session_, &vli, &vs, 2, &nv, views)) && nv == 2 &&
        (vs.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT)) {
        const Vec3 a = to_pose(views[0].pose).position, b = to_pose(views[1].pose).position;
        const float ipd = length(b - a);
        if (ipd > 0.04f && ipd < 0.09f) cs.ipd = ipd;
    }

    // controllers
    if (state_ == XR_SESSION_STATE_FOCUSED) {
        XrActiveActionSet aas{set_, XR_NULL_PATH};
        XrActionsSyncInfo sy{XR_TYPE_ACTIONS_SYNC_INFO};
        sy.countActiveActionSets = 1;
        sy.activeActionSets = &aas;
        xrSyncActions(session_, &sy);
    }
    for (int h = 0; h < 2; ++h) {
        Hand& hd = cs.hand[h];
        hd = Hand{};
        if (state_ != XR_SESSION_STATE_FOCUSED) continue;
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
        gi.subactionPath = hand_path_[h];
        XrActionStatePose ps{XR_TYPE_ACTION_STATE_POSE};
        gi.action = a_pose_;
        xrGetActionStatePose(session_, &gi, &ps);
        XrSpaceLocation gl{XR_TYPE_SPACE_LOCATION};
        if (ps.isActive && XR_SUCCEEDED(xrLocateSpace(grip_space_[h], local_, t, &gl)) &&
            (gl.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) && (gl.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) {
            hd.active = true;
            hd.grip = to_pose(gl.pose);
        }
        auto f = [&](XrAction a) {
            XrActionStateFloat s{XR_TYPE_ACTION_STATE_FLOAT};
            gi.action = a;
            return XR_SUCCEEDED(xrGetActionStateFloat(session_, &gi, &s)) && s.isActive ? s.currentState : 0.0f;
        };
        auto b = [&](XrAction a) {
            XrActionStateBoolean s{XR_TYPE_ACTION_STATE_BOOLEAN};
            gi.action = a;
            return XR_SUCCEEDED(xrGetActionStateBoolean(session_, &gi, &s)) && s.isActive && s.currentState;
        };
        hd.trigger = f(a_trigger_);
        hd.squeeze = f(a_squeeze_);
        XrActionStateVector2f v{XR_TYPE_ACTION_STATE_VECTOR2F};
        gi.action = a_stick_;
        if (XR_SUCCEEDED(xrGetActionStateVector2f(session_, &gi, &v)) && v.isActive) {
            hd.stick_x = v.currentState.x;
            hd.stick_y = v.currentState.y;
        }
        hd.stick_click = b(a_stick_click_);
        hd.button_lower = b(a_lower_);
        hd.button_upper = b(a_upper_);
        hd.menu = b(a_menu_);
    }
    return true;
}

void XrRuntime::destroy_swapchain(int eye)
{
    Chain& c = chain_[eye];
    if (c.sc && xrDestroySwapchain) xrDestroySwapchain(c.sc);
    c = Chain{};
}

void XrRuntime::upload(int eye, const Image& img)
{
    if (!session_ || img.w <= 0 || img.h <= 0) return;
    Chain& c = chain_[eye];
    if (c.sc && (c.w != img.w || c.h != img.h)) destroy_swapchain(eye);
    if (!c.sc) {
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = XR_SWAPCHAIN_USAGE_SAMPLED_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
        ci.format = format_;
        ci.sampleCount = 1;
        ci.width = uint32_t(img.w);
        ci.height = uint32_t(img.h);
        ci.faceCount = 1;
        ci.arraySize = 1;
        ci.mipCount = 1;
        if (!check(xrCreateSwapchain(session_, &ci, &c.sc), "xrCreateSwapchain")) { c.sc = XR_NULL_HANDLE; return; }
        c.w = img.w;
        c.h = img.h;
        uint32_t n = 0;
        xrEnumerateSwapchainImages(c.sc, 0, &n, nullptr);
#if defined(XR_USE_GRAPHICS_API_OPENGL)
        std::vector<XrSwapchainImageOpenGLKHR> im(n, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR});
#elif defined(XR_USE_GRAPHICS_API_OPENGL_ES)
        std::vector<XrSwapchainImageOpenGLESKHR> im(n, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});
#else
        std::vector<XrSwapchainImageBaseHeader> im(n, {XR_TYPE_UNKNOWN});
#endif
        xrEnumerateSwapchainImages(c.sc, n, &n, reinterpret_cast<XrSwapchainImageBaseHeader*>(im.data()));
#if defined(XR_USE_GRAPHICS_API_OPENGL) || defined(XR_USE_GRAPHICS_API_OPENGL_ES)
        for (auto& i : im) c.images.push_back(i.image);
#endif
        VP_INFO("OpenXR: eye %d swapchain %dx%d (%u images)", eye, img.w, img.h, n);
    }
    uint32_t idx = 0;
    XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (!check(xrAcquireSwapchainImage(c.sc, &ai, &idx), "xrAcquireSwapchainImage")) return;
    XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = XR_INFINITE_DURATION;
    if (check(xrWaitSwapchainImage(c.sc, &wi), "xrWaitSwapchainImage") && idx < c.images.size()) {
        glBindTexture(GL_TEXTURE_2D, c.images[idx]);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, img.w, img.h, GL_RGBA, GL_UNSIGNED_BYTE, img.px.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    xrReleaseSwapchainImage(c.sc, &ri);
    c.has_image = true;
}

void XrRuntime::end_frame(const Pose& screen, float width_m, float height_m, bool show)
{
    if (!in_frame_) return;
    in_frame_ = false;
    XrCompositionLayerQuad quad[2];
    const XrCompositionLayerBaseHeader* layers[2];
    uint32_t n = 0;
    if (show && frame_.shouldRender && chain_[0].has_image && chain_[1].has_image) {
        for (int e = 0; e < 2; ++e) {
            XrCompositionLayerQuad& q = quad[e];
            q = XrCompositionLayerQuad{XR_TYPE_COMPOSITION_LAYER_QUAD};
            q.space = local_;
            q.eyeVisibility = e == 0 ? XR_EYE_VISIBILITY_LEFT : XR_EYE_VISIBILITY_RIGHT;
            q.subImage.swapchain = chain_[e].sc;
            q.subImage.imageRect = {{0, 0}, {chain_[e].w, chain_[e].h}};
            q.subImage.imageArrayIndex = 0;
            q.pose = from_pose(screen);
            q.size = {width_m, height_m};
            layers[n++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&q);
        }
    }
    XrFrameEndInfo ei{XR_TYPE_FRAME_END_INFO};
    ei.displayTime = frame_.predictedDisplayTime;
    ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    ei.layerCount = n;
    ei.layers = n ? layers : nullptr;
    check(xrEndFrame(session_, &ei), "xrEndFrame");
}

void XrRuntime::haptics(const float amp[2])
{
    if (!session_ || state_ != XR_SESSION_STATE_FOCUSED) return;
    for (int h = 0; h < 2; ++h) {
        XrHapticActionInfo hi{XR_TYPE_HAPTIC_ACTION_INFO};
        hi.action = a_haptic_;
        hi.subactionPath = hand_path_[h];
        if (amp[h] > 0.01f) {
            XrHapticVibration v{XR_TYPE_HAPTIC_VIBRATION};
            v.amplitude = std::clamp(amp[h], 0.0f, 1.0f);
            v.duration = 100'000'000;            // 100 ms, renewed every frame
            v.frequency = XR_FREQUENCY_UNSPECIFIED;
            xrApplyHapticFeedback(session_, &hi, reinterpret_cast<const XrHapticBaseHeader*>(&v));
        } else if (last_amp_[h] > 0.01f) {
            xrStopHapticFeedback(session_, &hi);
        }
        last_amp_[h] = amp[h];
    }
}

} // namespace vp::vr
