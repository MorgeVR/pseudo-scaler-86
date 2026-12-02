// Pseudo Scaler 86 - Meta Quest (standalone, OpenXR on Android).
//
// Files live in /sdcard/PseudoScaler86 (roms/, ps86.ini, states/) once the
// app has "all files access"; until then in the app's own folder
// (Android/data/com.morgevr.pseudoscaler86/files), which is also searched
// for ROMs.
#include <cstdint>
#include <cstdio>
#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/log.h"
#include "frontend/config.h"
#include "vr/screen_anchor.h"
#include "vr/vr_app.h"
#include "vr/xr_runtime.h"

using namespace vp;
using namespace vp::vr;

namespace {

// AAudio output fed from a ring buffer (the game thread writes, the audio
// callback reads)
class AAudioSink : public AudioSink {
public:
    bool open()
    {
        AAudioStreamBuilder* b = nullptr;
        if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return false;
        AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setChannelCount(b, 2);
        AAudioStreamBuilder_setSampleRate(b, 48000);
        AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setSharingMode(b, AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setDataCallback(b, &AAudioSink::callback, this);
        const aaudio_result_t r = AAudioStreamBuilder_openStream(b, &stream_);
        AAudioStreamBuilder_delete(b);
        if (r != AAUDIO_OK) { stream_ = nullptr; return false; }
        rate_ = AAudioStream_getSampleRate(stream_);
        ring_.assign(size_t(rate_) * 2, 0);   // one second, stereo
        AAudioStream_requestStart(stream_);
        return true;
    }
    ~AAudioSink() override
    {
        if (stream_) { AAudioStream_requestStop(stream_); AAudioStream_close(stream_); }
    }
    int rate() const override { return rate_; }
    int queued_frames() const override
    {
        std::lock_guard<std::mutex> l(mu_);
        return int(fill_ / 2);
    }
    void push(const int16_t* s, size_t frames) override
    {
        std::lock_guard<std::mutex> l(mu_);
        const size_t n = std::min(frames * 2, ring_.size() - fill_);
        for (size_t i = 0; i < n; ++i) ring_[(head_ + fill_ + i) % ring_.size()] = s[i];
        fill_ += n;
    }
    void clear() override
    {
        std::lock_guard<std::mutex> l(mu_);
        fill_ = 0;
    }

private:
    static aaudio_data_callback_result_t callback(AAudioStream*, void* user, void* data, int32_t frames)
    {
        auto* self = static_cast<AAudioSink*>(user);
        auto* out = static_cast<int16_t*>(data);
        std::lock_guard<std::mutex> l(self->mu_);
        const size_t want = size_t(frames) * 2;
        const size_t n = std::min(want, self->fill_);
        for (size_t i = 0; i < n; ++i) out[i] = self->ring_[(self->head_ + i) % self->ring_.size()];
        std::fill(out + n, out + want, int16_t(0));
        self->head_ = (self->head_ + n) % self->ring_.size();
        self->fill_ -= n;
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    AAudioStream* stream_ = nullptr;
    int rate_ = 48000;
    mutable std::mutex mu_;
    std::vector<int16_t> ring_;
    size_t head_ = 0, fill_ = 0;
};

bool make_dir(const std::string& p)
{
    if (mkdir(p.c_str(), 0775) == 0) return true;
    struct stat st{};
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool writable_dir(const std::string& p)
{
    if (!make_dir(p)) return false;
    const std::string probe = p + "/.ps86_probe";
    FILE* f = std::fopen(probe.c_str(), "w");
    if (!f) return false;
    std::fclose(f);
    std::remove(probe.c_str());
    return true;
}

struct AppState {
    bool resumed = false;
    bool window = false;
};

void on_cmd(android_app* app, int32_t cmd)
{
    auto* st = static_cast<AppState*>(app->userData);
    switch (cmd) {
    case APP_CMD_RESUME: st->resumed = true; break;
    case APP_CMD_PAUSE: st->resumed = false; break;
    case APP_CMD_INIT_WINDOW: st->window = true; break;
    case APP_CMD_TERM_WINDOW: st->window = false; break;
    default: break;
    }
}

} // namespace

void android_main(android_app* app)
{
    AppState st;
    app->userData = &st;
    app->onAppCmd = on_cmd;

    // ---- files
    const std::string own = app->activity->externalDataPath ? app->activity->externalDataPath : "/sdcard/Android/data/com.morgevr.pseudoscaler86/files";
    const std::string shared = "/sdcard/PseudoScaler86";
    make_dir(own);
    const bool shared_ok = writable_dir(shared);
    const std::string data = shared_ok ? shared : own;
    make_dir(data + "/roms");
    make_dir(own + "/roms");
    log_file() = std::fopen((data + "/ps86.log").c_str(), "w");
    VP_INFO("Pseudo Scaler 86 for Quest: files in %s", data.c_str());
    const std::string config_path = data + "/ps86.ini";
    Config cfg;
    cfg.load(config_path);

    // ---- OpenXR + OpenGL ES
    JNIEnv* env = nullptr;
    app->activity->vm->AttachCurrentThread(&env, nullptr);
    set_android_context(app->activity->vm, app->activity->clazz);
    XrInstanceCreateInfoAndroidKHR aci{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    aci.applicationVM = app->activity->vm;
    aci.applicationActivity = app->activity->clazz;
    XrRuntime xr;
    std::string err;
    if (!xr.create_instance("Pseudo Scaler 86", &aci, err)) {
        __android_log_print(ANDROID_LOG_ERROR, "ps86", "OpenXR: %s", err.c_str());
        VP_ERROR("OpenXR: %s", err.c_str());
        ANativeActivity_finish(app->activity);
        return;
    }
    uint64_t es_min = 0, es_max = 0;
    xr.graphics_requirements(es_min, es_max, err);

    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(dpy, nullptr, nullptr);
    const EGLint cfg_attr[] = {EGL_RENDERABLE_TYPE, 0x0040 /* EGL_OPENGL_ES3_BIT */, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                               EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLConfig ecfg = nullptr;
    EGLint n = 0;
    eglChooseConfig(dpy, cfg_attr, &ecfg, 1, &n);
    const EGLint ctx_attr[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, ecfg, EGL_NO_CONTEXT, ctx_attr);
    const EGLint pb_attr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    EGLSurface surf = eglCreatePbufferSurface(dpy, ecfg, pb_attr);
    if (!ctx || !eglMakeCurrent(dpy, surf, surf, ctx)) {
        VP_ERROR("EGL: no OpenGL ES 3 context");
        ANativeActivity_finish(app->activity);
        return;
    }
    XrGraphicsBindingOpenGLESAndroidKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
    binding.display = dpy;
    binding.config = ecfg;
    binding.context = ctx;
    if (!xr.create_session(&binding, err)) {
        VP_ERROR("OpenXR: %s", err.c_str());
        ANativeActivity_finish(app->activity);
        return;
    }

    AAudioSink audio;
    Platform pf;
    pf.name = "Quest";
    pf.rom_dir = data + "/roms";
    pf.extra_rom_dir = shared_ok ? own + "/roms" : shared + "/roms";
    pf.data_dir = data;
    pf.audio = cfg.audio && audio.open() ? &audio : nullptr;
    pf.auto_scale = 2;
    pf.flip_y = true;
    pf.can_quit = true;
    VrApp vapp(cfg, pf, config_path);
    vapp.start();

    Image eye[2];
    uint64_t serial = 0;
    ScreenAnchor anchor;
    bool finishing = false;
    while (!app->destroyRequested) {
        // Android events: block only while nothing runs
        for (;;) {
            int events = 0;
            android_poll_source* source = nullptr;
            const int timeout = (xr.session_running() || st.resumed) ? 0 : 100;
            if (ALooper_pollOnce(timeout, nullptr, &events, reinterpret_cast<void**>(&source)) < 0) break;
            if (source) source->process(app, source);
            if (app->destroyRequested) break;
        }
        if (app->destroyRequested) break;
        if (vapp.quit_requested() && !finishing) { xr.request_exit(); finishing = true; }
        xr.poll_events();
        if (xr.exit_requested()) {
            static bool finish_called = false;
            if (!finish_called) { ANativeActivity_finish(app->activity); finish_called = true; }
            // keep pumping events until Android destroys the activity
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }
        if (!xr.session_running()) {
            vapp.set_focus(false);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        vapp.set_focus(xr.focused());
        ControllerState cs;
        if (!xr.begin_frame(cs)) continue;
        const ScreenGeometry g = vapp.screen();
        if (vapp.take_recenter() || xr.reference_changed()) anchor.valid = false;
        if (!anchor.valid && cs.head_valid) anchor.recenter(cs.head);
        vapp.set_controllers(cs, anchor.forward);
        if (vapp.take_frame(serial, eye[0], eye[1])) {
            xr.upload(0, eye[0]);
            xr.upload(1, eye[1]);
        }
        xr.end_frame(anchor.pose(g), g.width, g.width / g.aspect, anchor.valid);
        float amp[2];
        vapp.haptics(amp);
        xr.haptics(amp);
    }
    vapp.stop();
    app->activity->vm->DetachCurrentThread();
}
