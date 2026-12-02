// Pseudo Scaler 86 - PC VR (OpenXR): ps86-vr.exe
//
// Runs with any OpenXR runtime on Windows: Virtual Desktop (VDXR or
// SteamVR), Meta Quest Link / Air Link, SteamVR headsets, WMR. Each eye
// sees its own picture of the game on a virtual screen. Steering with the VR
// controllers (two-hand wheel, one-hand tilt or thumbstick) and their
// vibration, plus everything the desktop version reads: a steering wheel
// with force feedback, a gamepad and the keyboard. Settings are shared with
// ps86.exe (ps86.ini, [vr] section for the headset ones).
//
// Keys: Esc / Tab menu, arrows + Enter in the menu, R recentre the screen.
// OpenXR / OpenGL / windows.h first, then SDL
#include <cstdint>
#include <cstdlib>
#include "vr/xr_runtime.h"

#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

#include "core/log.h"
#include "frontend/config.h"
#include "frontend/wheel.h"
#include "vr/screen_anchor.h"
#include "vr/vr_app.h"

namespace fs = std::filesystem;
using namespace vp;
using namespace vp::vr;

namespace {

class SdlAudio : public AudioSink {
public:
    bool open()
    {
        SDL_AudioSpec want{}, have{};
        want.freq = 48000;
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 512;
        dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
        if (!dev_) return false;
        rate_ = have.freq;
        SDL_PauseAudioDevice(dev_, 0);
        return true;
    }
    ~SdlAudio() override { if (dev_) SDL_CloseAudioDevice(dev_); }
    int rate() const override { return rate_; }
    int queued_frames() const override { return dev_ ? int(SDL_GetQueuedAudioSize(dev_) / 4) : 0; }
    void push(const int16_t* s, size_t frames) override { if (dev_) SDL_QueueAudio(dev_, s, Uint32(frames * 4)); }
    void clear() override { if (dev_) SDL_ClearQueuedAudio(dev_); }

private:
    SDL_AudioDeviceID dev_ = 0;
    int rate_ = 48000;
};

void error_box(const std::string& msg)
{
    VP_ERROR("%s", msg.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Pseudo Scaler 86 VR", msg.c_str(), nullptr);
}

bool is_wheel_device(int index, const Wheel& wheel)
{
    if (SDL_JoystickGetDeviceType(index) == SDL_JOYSTICK_TYPE_WHEEL) return true;
    return wheel.present() && SDL_JoystickGetDeviceInstanceID(index) == wheel.instance();
}

} // namespace

int main(int argc, char** argv)
{
    log_file() = std::fopen("ps86-vr.log", "w");
    const std::string config_path = "ps86.ini";
    Config cfg;
    cfg.load(config_path);
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--roms" && i + 1 < argc) cfg.rom_dir = argv[++i];
    }

#ifdef _WIN32
    if (cfg.wheel.enabled && cfg.wheel.directinput >= 1) {
        // wheels through DirectInput so their force feedback works (see ps86.exe)
        SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
        SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "0");
        SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "0");
    }
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK | SDL_INIT_HAPTIC | SDL_INIT_EVENTS) != 0) {
        error_box(std::string("SDL_Init: ") + SDL_GetError());
        return 1;
    }

    XrRuntime xr;
    std::string err;
    if (!xr.create_instance("Pseudo Scaler 86", nullptr, err)) { error_box("OpenXR: " + err); return 1; }
    uint64_t gl_min = 0, gl_max = 0;
    if (!xr.graphics_requirements(gl_min, gl_max, err)) { error_box("OpenXR: " + err); return 1; }

    // a small desktop window that mirrors the left eye (and owns the GL context)
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, std::max(3, int(XR_VERSION_MAJOR(gl_min))));
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, int(XR_VERSION_MAJOR(gl_min)) > 3 ? int(XR_VERSION_MINOR(gl_min)) : 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_Window* win = SDL_CreateWindow("Pseudo Scaler 86 VR", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 720,
                                       SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
    if (!win) { error_box(std::string("SDL_CreateWindow: ") + SDL_GetError()); return 1; }
    SDL_GLContext gl = SDL_GL_CreateContext(win);
    if (!gl) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, 0);
        gl = SDL_GL_CreateContext(win);
    }
    if (!gl) { error_box(std::string("OpenGL context: ") + SDL_GetError()); return 1; }
    SDL_GL_MakeCurrent(win, gl);
    SDL_GL_SetSwapInterval(0);   // the headset paces the loop, not the monitor
    VP_INFO("OpenGL %s", reinterpret_cast<const char*>(glGetString(GL_VERSION)));

#if defined(XR_USE_PLATFORM_WIN32)
    XrGraphicsBindingOpenGLWin32KHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR};
    binding.hDC = wglGetCurrentDC();
    binding.hGLRC = wglGetCurrentContext();
    const void* bind = &binding;
#else
    const void* bind = nullptr;   // other systems: no binding in this build
#endif
    if (!xr.create_session(bind, err)) { error_box("OpenXR: " + err); return 1; }
    SDL_SetWindowTitle(win, ("Pseudo Scaler 86 VR - " + xr.system_name() + " (" + xr.runtime_name() + ")").c_str());

    SdlAudio audio;
    Platform pf;
    pf.name = "PC VR";
    pf.rom_dir = cfg.rom_dir;
    pf.data_dir = ".";
    pf.audio = cfg.audio && audio.open() ? &audio : nullptr;
    pf.auto_scale = 4;
    pf.flip_y = true;
    VrApp app(cfg, pf, config_path);
    app.start();

    Wheel wheel(cfg.wheel);
    SDL_GameController* pad = nullptr;
    auto open_devices = [&] {
        if (cfg.wheel.enabled) wheel.open();
        for (int i = 0; i < SDL_NumJoysticks() && !pad; ++i)
            if (SDL_IsGameController(i) && !is_wheel_device(i, wheel)) pad = SDL_GameControllerOpen(i);
    };
    open_devices();
    if (wheel.present()) VP_INFO("wheel: %s", wheel.name().c_str());

    Image eye[2];
    uint64_t serial = 0;
    ScreenAnchor anchor;
    float key_steer = 0.0f;
    bool quitting = false;
    auto last = std::chrono::steady_clock::now();

    while (!xr.exit_requested()) {
        // ---- desktop events: keyboard, gamepad, wheel
        int gear_event = 0;
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) { quitting = true; continue; }
            if (ev.type == SDL_CONTROLLERDEVICEADDED && !pad && !is_wheel_device(ev.cdevice.which, wheel)) { pad = SDL_GameControllerOpen(ev.cdevice.which); continue; }
            if (ev.type == SDL_JOYDEVICEADDED && !wheel.present() && cfg.wheel.enabled) { wheel.open(); continue; }
            if (ev.type == SDL_JOYDEVICEREMOVED && wheel.present() && ev.jdevice.which == wheel.instance()) { wheel.close(); continue; }
            switch (wheel.on_event(ev, app.menu_open())) {
            case Wheel::Action::Menu: app.push_key(MenuKey::Toggle); continue;
            case Wheel::Action::MenuUp: app.push_key(MenuKey::Up); continue;
            case Wheel::Action::MenuDown: app.push_key(MenuKey::Down); continue;
            case Wheel::Action::MenuLeft: app.push_key(MenuKey::Left); continue;
            case Wheel::Action::MenuRight: app.push_key(MenuKey::Right); continue;
            case Wheel::Action::MenuSelect: app.push_key(MenuKey::Enter); continue;
            case Wheel::Action::GearToggle: gear_event = 2; continue;
            case Wheel::Action::GearLow: gear_event = -1; continue;
            case Wheel::Action::GearHigh: gear_event = 1; continue;
            default: break;
            }
            if (ev.type == SDL_KEYDOWN) {
                switch (ev.key.keysym.sym) {
                case SDLK_ESCAPE: case SDLK_TAB: if (!ev.key.repeat) app.push_key(app.menu_open() ? MenuKey::Back : MenuKey::Toggle); break;
                case SDLK_UP: if (app.menu_open()) app.push_key(MenuKey::Up); break;
                case SDLK_DOWN: if (app.menu_open()) app.push_key(MenuKey::Down); break;
                case SDLK_LEFT: if (app.menu_open()) app.push_key(MenuKey::Left); break;
                case SDLK_RIGHT: if (app.menu_open()) app.push_key(MenuKey::Right); break;
                case SDLK_RETURN: case SDLK_KP_ENTER: if (!ev.key.repeat) app.push_key(MenuKey::Enter); break;
                case SDLK_SPACE: if (!ev.key.repeat && !app.menu_open()) gear_event = 2; break;
                case SDLK_r: anchor.valid = false; break;
                default: break;
                }
            } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                const bool menu = app.menu_open();
                switch (ev.cbutton.button) {
                case SDL_CONTROLLER_BUTTON_GUIDE: app.push_key(MenuKey::Toggle); break;
                case SDL_CONTROLLER_BUTTON_START:
                    if (pad && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK)) app.push_key(MenuKey::Toggle);
                    break;
                case SDL_CONTROLLER_BUTTON_DPAD_UP: if (menu) app.push_key(MenuKey::Up); break;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: if (menu) app.push_key(MenuKey::Down); break;
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: if (menu) app.push_key(MenuKey::Left); break;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: if (menu) app.push_key(MenuKey::Right); break;
                case SDL_CONTROLLER_BUTTON_A: if (menu) app.push_key(MenuKey::Enter); break;
                case SDL_CONTROLLER_BUTTON_B: if (menu) app.push_key(MenuKey::Back); else gear_event = 2; break;
                default: break;
                }
            }
        }
        if (quitting || app.quit_requested()) { xr.request_exit(); quitting = false; }

        const auto now = std::chrono::steady_clock::now();
        const float dt = std::min(0.25f, std::chrono::duration<float>(now - last).count());
        last = now;

        // keyboard / pad / wheel driving input
        ExternalInput ext;
        {
            const Uint8* ks = SDL_GetKeyboardState(nullptr);
            Inputs& in = ext.in;
            const bool menu = app.menu_open();
            const int dir = menu ? 0 : (ks[SDL_SCANCODE_RIGHT] ? 1 : 0) - (ks[SDL_SCANCODE_LEFT] ? 1 : 0);
            if (dir) key_steer = std::clamp(key_steer + float(dir) * cfg.steer_speed * dt, -1.0f, 1.0f);
            else key_steer -= std::copysign(std::min(std::fabs(key_steer), cfg.steer_speed * 2.0f * dt), key_steer);
            in.steer = key_steer;
            in.accel = !menu && (ks[SDL_SCANCODE_UP] || ks[SDL_SCANCODE_Z]) ? 1.0f : 0.0f;
            in.brake = !menu && (ks[SDL_SCANCODE_DOWN] || ks[SDL_SCANCODE_X]) ? 1.0f : 0.0f;
            in.turbo = ks[SDL_SCANCODE_LSHIFT] || ks[SDL_SCANCODE_C];
            in.coin1 = ks[SDL_SCANCODE_5];
            in.coin2 = ks[SDL_SCANCODE_6];
            in.start1 = ks[SDL_SCANCODE_1];
            in.service = ks[SDL_SCANCODE_9];
            in.test = ks[SDL_SCANCODE_F2];
            in.fire = ks[SDL_SCANCODE_LCTRL] || ks[SDL_SCANCODE_V];
            if (pad && !menu) {
                const int lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
                if (std::abs(lx) > cfg.deadzone)
                    in.steer = std::clamp(float(lx - std::copysign(cfg.deadzone, lx)) / float(32767 - cfg.deadzone), -1.0f, 1.0f);
                const int ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
                if (std::abs(ly) > cfg.deadzone)
                    in.stick_y = std::clamp(float(ly - std::copysign(cfg.deadzone, ly)) / float(32767 - cfg.deadzone), -1.0f, 1.0f);
                in.accel = std::max(in.accel, SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) / 32767.0f);
                in.brake = std::max(in.brake, SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) / 32767.0f);
                in.turbo = in.turbo || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A);
                in.fire = in.fire || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_X);
                in.coin1 = in.coin1 || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK);
                in.start1 = in.start1 || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START);
            }
            if (!menu) wheel.read(in);
            ext.present = true;
            ext.gear_event = gear_event;
        }
        app.set_external(ext);

        // ---- headset
        xr.poll_events();
        if (!xr.session_running()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }
        app.set_focus(xr.focused());
        ControllerState cs;
        if (!xr.begin_frame(cs)) continue;
        const ScreenGeometry g = app.screen();
        if (app.take_recenter() || xr.reference_changed()) anchor.valid = false;
        if (!anchor.valid && cs.head_valid) anchor.recenter(cs.head);
        app.set_controllers(cs, anchor.forward);
        if (app.take_frame(serial, eye[0], eye[1])) {
            xr.upload(0, eye[0]);
            xr.upload(1, eye[1]);
            // mirror the left eye in the desktop window
            int ww = 0, wh = 0;
            SDL_GL_GetDrawableSize(win, &ww, &wh);
            glViewport(0, 0, ww, wh);
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            const float z = std::min(float(ww) / float(eye[0].w), float(wh) / float(eye[0].h));
            glMatrixMode(GL_PROJECTION);
            glLoadIdentity();
            glOrtho(0, ww, 0, wh, -1, 1);
            glMatrixMode(GL_MODELVIEW);
            glLoadIdentity();
            glRasterPos2f((float(ww) - float(eye[0].w) * z) * 0.5f, (float(wh) - float(eye[0].h) * z) * 0.5f);
            glPixelZoom(z, z);
            glDrawPixels(eye[0].w, eye[0].h, GL_RGBA, GL_UNSIGNED_BYTE, eye[0].px.data());
            SDL_GL_SwapWindow(win);
        }
        xr.end_frame(anchor.pose(g), g.width, g.width / g.aspect, anchor.valid);

        float amp[2];
        app.haptics(amp);
        xr.haptics(amp);
        wheel.update_ffb(app.feedback(), app.menu_open() || !app.playing(), true, pad, dt);
    }

    app.stop();
    wheel.stop_ffb(pad);
    wheel.close();
    if (pad) SDL_GameControllerClose(pad);
    SDL_GL_DeleteContext(gl);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
