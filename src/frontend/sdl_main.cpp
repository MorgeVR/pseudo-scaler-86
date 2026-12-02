// Pseudo Scaler 86 - SDL2 desktop frontend.
//
//   ps86 [--game chasehq] [path/to/chasehq.zip] [--stereo N] [--scale N] [--fullscreen | --windowed]
//
// Keys:   arrows / Z X     steer, accelerate (Up or Z), brake (Down or X)
//         Space            gear lever (low/high)      Left Shift or C  turbo
//         5 / 6            coin 1 / coin 2            1                start
//         9                service coin               F2               test switch (hold)
//         F12              cycle stereo mode          Shift+F12        cycle 3D depth
//         Page Up / Down   3D depth +5 / -5           Home / End       HUD further / nearer
//         Insert / Delete  3D pop-out +25% / -25%     (all three are remembered per game)
//         F10              cycle 3D pop-out           F8               cycle render scale
//         F11 / Alt+Enter  fullscreen                 F9               screenshot
//         F3               reset                      P                pause
//         F4               back to the game picker (when started without --game)
//         M                mute                       - / =            volume
//         F5 / F7          save / load state          F6               next state slot (0-9)
//         Esc / Tab        settings menu (3D, video, sound, states, game selection, quit)
// Flight games (Night Striker): arrows / left stick fly, Z / Ctrl / Space / A / RT fire.
// Gamepad: left stick steer, RT accelerate, LT brake, A turbo, B gear,
//          Back coin, Start start, D-pad up/down 3D depth, left/right HUD depth,
//          LB / RB 3D pop-out, Guide (or Back + Start) settings menu.
#include <functional>
#include <vector>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <string>
#include <thread>

#include "core/log.h"
#include "frontend/audio_out.h"
#include "frontend/config.h"
#include "frontend/menu.h"
#include "frontend/wheel.h"
#include "frontend/osd.h"
#include "frontend/sdl_paint.h"
#include "game.h"
#include "video/resample.h"
#include "video/stereo.h"

using namespace vp;
namespace fs = std::filesystem;

static const char* CONFIG_FILE = "ps86.ini";
static constexpr int DEPTH_STEP = 5; // 3D depth change per key / D-pad press

namespace {

struct Textures {
    SDL_Texture* t[2] = {nullptr, nullptr};
    int w = 0, h = 0;
    void ensure(SDL_Renderer* r, int width, int height)
    {
        if (w == width && h == height && t[0]) return;
        for (auto& x : t) if (x) SDL_DestroyTexture(x);
        for (auto& x : t)
            x = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, width, height);
        w = width; h = height;
    }
    void upload(int i, const Image& img) { SDL_UpdateTexture(t[i], nullptr, img.px.data(), img.w * 4); }
    ~Textures() { for (auto& x : t) if (x) SDL_DestroyTexture(x); }
};

// Largest rect of aspect 'ar' (w/h) centred in the window.
SDL_Rect fit(int ww, int wh, double ar)
{
    SDL_Rect r;
    if (double(ww) / wh > ar) { r.h = wh; r.w = int(std::lround(wh * ar)); }
    else { r.w = ww; r.h = int(std::lround(ww / ar)); }
    r.x = (ww - r.w) / 2;
    r.y = (wh - r.h) / 2;
    return r;
}

std::string find_rom(const std::string& given, const Config& cfg, const std::string& id)
{
    if (!given.empty()) return given;
    std::vector<std::string> names{id};
    for (auto& g : game_registry())
        if (id == g.id && g.alt_zips) {
            std::istringstream ss(g.alt_zips);
            for (std::string n; ss >> n;) names.push_back(n);
        }
    for (const std::string& n : names)
        for (const std::string& p : {cfg.rom_dir + "/" + n + ".zip", cfg.rom_dir + "/" + n, n + ".zip", "roms/" + n + ".zip"})
            if (fs::exists(p)) return p;
    return cfg.rom_dir + "/" + id + ".zip";
}

std::string g_pick_shot; // --pick-shot file: save the picker once and quit (testing)

// A device index that is the opened wheel (so it is not also used as a gamepad)
// Windows: a wheel that Windows also offers as an Xbox (XInput) device is
// read through XInput / raw input, where SDL has no force feedback; the same
// wheel through DirectInput has it. Switch SDL to DirectInput for wheels.
void use_directinput_hints()
{
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "0");
    SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "0");
}

bool is_wheel_device(int index, const Wheel& wheel)
{
    if (SDL_JoystickGetDeviceType(index) == SDL_JOYSTICK_TYPE_WHEEL) return true;
    return wheel.present() && SDL_JoystickGetDeviceInstanceID(index) == wheel.instance();
}

// Game picker: Up/Down (keys, D-pad or stick) and Enter / A / Start. Drawn
// into each eye's area of the current stereo layout so it can be read in a
// headset. Returns the chosen id, or "" to quit.
std::string pick_game(SDL_Window* win, SDL_Renderer* ren, SDL_GameController*& pad, Wheel& wheel, Config& cfg,
                      const std::vector<const GameEntry*>& games)
{
    int sel = 0;
    for (size_t i = 0; i < games.size(); ++i) if (cfg.last_game == games[i]->id) sel = int(i);
    SDL_SetWindowTitle(win, "Pseudo Scaler 86 - choose a game");
    bool stick_centered = true;
    for (;;) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            const int n = int(games.size());
            if (ev.type == SDL_QUIT) return {};
            if (ev.type == SDL_CONTROLLERDEVICEADDED && !pad && !is_wheel_device(ev.cdevice.which, wheel))
                pad = SDL_GameControllerOpen(ev.cdevice.which);
            if (ev.type == SDL_JOYDEVICEADDED && !wheel.present()) wheel.open();
            if (ev.type == SDL_JOYDEVICEREMOVED && wheel.present() && ev.jdevice.which == wheel.instance()) wheel.close();
            // wheel: hat or D-pad chooses, the start / fire / turbo button starts
            switch (wheel.on_event(ev, true)) {
                case Wheel::Action::MenuUp: sel = (sel + n - 1) % n; break;
                case Wheel::Action::MenuDown: sel = (sel + 1) % n; break;
                case Wheel::Action::MenuSelect: return games[size_t(sel)]->id;
                default: break;
            }
            if (ev.type == SDL_KEYDOWN) {
                const auto k = ev.key.keysym.sym;
                if (k == SDLK_ESCAPE) return {};
                if (k == SDLK_UP) sel = (sel + n - 1) % n;
                if (k == SDLK_DOWN) sel = (sel + 1) % n;
                if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE || k == SDLK_1) return games[size_t(sel)]->id;
                if (k == SDLK_F11) {
                    cfg.fullscreen = !cfg.fullscreen;
                    SDL_SetWindowFullscreen(win, cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                }
            }
            if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                const auto b = ev.cbutton.button;
                if (b == SDL_CONTROLLER_BUTTON_DPAD_UP) sel = (sel + n - 1) % n;
                if (b == SDL_CONTROLLER_BUTTON_DPAD_DOWN) sel = (sel + 1) % n;
                if (b == SDL_CONTROLLER_BUTTON_A || b == SDL_CONTROLLER_BUTTON_START) return games[size_t(sel)]->id;
            }
            if (ev.type == SDL_CONTROLLERAXISMOTION && ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) {
                if (std::abs(ev.caxis.value) < 8000) stick_centered = true;
                else if (stick_centered) {
                    stick_centered = false;
                    sel = ev.caxis.value < 0 ? (sel + n - 1) % n : (sel + 1) % n;
                }
            }
        }

        int ww, wh;
        SDL_GetRendererOutputSize(ren, &ww, &wh);
        SDL_SetRenderDrawColor(ren, 8, 10, 24, 255);
        SDL_RenderClear(ren);
        // eye rectangles for the current layout (text squeezed like the game picture)
        const stereo::Mode m = cfg.stereo.mode;
        const bool full = m == stereo::Mode::FullSBS || m == stereo::Mode::HalfSBSCross;
        std::vector<std::pair<SDL_Rect, std::pair<float, float>>> eyes;
        if (m == stereo::Mode::HalfSBS || full) {
            SDL_Rect r = fit(ww, wh, 4.0 / 3.0 * (full ? 2.0 : 1.0));
            eyes.push_back({{r.x, r.y, r.w / 2, r.h}, {full ? 1.0f : 0.5f, 1.0f}});
            eyes.push_back({{r.x + r.w / 2, r.y, r.w - r.w / 2, r.h}, {full ? 1.0f : 0.5f, 1.0f}});
        } else if (m == stereo::Mode::HalfTAB) {
            SDL_Rect r = fit(ww, wh, 4.0 / 3.0);
            eyes.push_back({{r.x, r.y, r.w, r.h / 2}, {1.0f, 0.5f}});
            eyes.push_back({{r.x, r.y + r.h / 2, r.w, r.h - r.h / 2}, {1.0f, 0.5f}});
        } else {
            eyes.push_back({fit(ww, wh, 4.0 / 3.0), {1.0f, 1.0f}});
        }
        for (auto& [e, sc] : eyes) {
            const float xs = sc.first, ys = sc.second;
            const float H = float(e.h) / ys;               // unsqueezed height
            const float W = float(e.w) / xs;
            const float big = crisp_px(H * 0.009f, xs, ys);
            // list font: fits the longest title in the width; whole screen pixels
            size_t longest = 0;
            for (auto* g : games) longest = std::max(longest, std::strlen(g->title) + 4);
            const float small = crisp_px(std::min(H * 0.0055f, W * 0.9f / (6.0f * float(longest))), xs, ys);
            const float hint = crisp_px(small * 0.8f, xs, ys);
            auto centered = [&](const std::string& t, float y, float px, Rgba c) {
                draw_text(SdlPainter{ren}, std::round(e.x + (e.w - text_width(t, px) * xs) * 0.5f), std::round(e.y + y * ys), px, xs, ys, t, c);
            };
            centered("PSEUDO SCALER 86", H * 0.12f, big, {255, 230, 90, 255});
            centered("CHOOSE A GAME", H * 0.24f, small, {150, 160, 190, 255});
            // the list scrolls with the selection when it does not fit
            const float line_h = small * 11.0f;
            const float top = H * 0.33f, bottom = H * 0.82f;
            const int n_games = int(games.size());
            const int fit_n = std::max(3, int((bottom - top) / line_h));
            const int count = std::min(n_games, fit_n);
            const int first = std::clamp(sel - count / 2, 0, n_games - count);
            for (int k = 0; k < count; ++k) {
                const size_t i = size_t(first + k);
                const bool on = int(i) == sel;
                const float y = top + line_h * float(k);
                const std::string t = std::string(on ? "> " : "  ") + games[i]->title + (on ? " <" : "  ");
                if (on) {
                    SDL_SetRenderDrawColor(ren, 40, 60, 120, 255);
                    SDL_FRect bar{float(e.x) + e.w * 0.04f, std::round(e.y + (y - small * 1.5f) * ys), e.w * 0.92f, small * 10.0f * ys};
                    SDL_RenderFillRectF(ren, &bar);
                }
                centered(t, y, small, on ? Rgba{255, 255, 255, 255} : Rgba{150, 160, 190, 255});
            }
            if (count < n_games) {
                if (first > 0) centered("^", top - line_h * 0.8f, small, {110, 120, 150, 255});
                if (first + count < n_games) centered("v", top + line_h * float(count) - small * 2.0f, small, {110, 120, 150, 255});
            }
            centered("UP/DOWN TO CHOOSE  -  ENTER OR A TO START", H * 0.87f, hint, {110, 120, 150, 255});
            centered("F4 IN A GAME RETURNS HERE  -  ESC QUITS", H * 0.92f, hint, {110, 120, 150, 255});
        }
        if (!g_pick_shot.empty()) {
            Image shot;
            shot.resize(ww, wh);
            SDL_RenderReadPixels(ren, nullptr, SDL_PIXELFORMAT_ABGR8888, shot.px.data(), ww * 4);
            write_png(g_pick_shot, shot);
            return {};
        }
        SDL_RenderPresent(ren);
        SDL_Delay(cfg.vsync ? 0 : 15);
    }
}

} // namespace

int main(int argc, char** argv)
{
    log_file() = std::fopen("ps86.log", "w"); // for reporting problems (wheel, ROMs)
    Config cfg;
    // settings from before the rename (Vanishing Point) carry over once
    if (!fs::exists(CONFIG_FILE) && fs::exists("vpoint.ini")) cfg.load("vpoint.ini");
    else cfg.load(CONFIG_FILE);
    std::string game_id, rom_arg, shot_file;
    long shot_frame = -1; // --shot N file: capture the window after N frames and exit (testing)
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--game") game_id = next();
        else if (a == "--stereo") cfg.stereo.mode = stereo::Mode(std::clamp(std::atoi(next().c_str()), 0, int(stereo::Mode::Count) - 1));
        else if (a == "--depth") cfg.stereo.depth = std::atoi(next().c_str());
        else if (a == "--scale") cfg.scale = std::clamp(std::atoi(next().c_str()), 0, 8);
        else if (a == "--fullscreen") cfg.fullscreen = true;
        else if (a == "--windowed") cfg.fullscreen = false;
        else if (a == "--pick-shot") g_pick_shot = next();
        else if (a == "--shot") { shot_frame = std::atol(next().c_str()); shot_file = next(); }
        else if (a == "--list") {
            for (auto& g : game_registry()) std::printf("%-12s %s\n", g.id, g.title);
            return 0;
        }
        else if (!a.empty() && a[0] != '-') rom_arg = a;
        else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; }
    }

    if (game_id.empty() && !rom_arg.empty()) {
        // a zip given on the command line (or dropped on the exe) names the game
        const std::string stem = fs::path(rom_arg).stem().string();
        for (auto& g : game_registry()) if (stem == g.id) game_id = g.id;
    }

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, cfg.smooth ? "linear" : "nearest");
#ifdef _WIN32
    bool directinput = cfg.wheel.enabled && cfg.wheel.directinput == 2;
    if (directinput) use_directinput_hints();
#else
    bool directinput = true; // nothing to switch
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS | SDL_INIT_AUDIO) != 0) {
        VP_ERROR("SDL_Init: %s", SDL_GetError());
        return 1;
    }
    const bool wide_start = cfg.stereo.mode == stereo::Mode::FullSBS || cfg.stereo.mode == stereo::Mode::HalfSBSCross;
    SDL_Window* win = SDL_CreateWindow("Pseudo Scaler 86", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       320 * cfg.window_scale * (wide_start ? 2 : 1), 240 * cfg.window_scale,
                                       SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!win) { VP_ERROR("SDL_CreateWindow: %s", SDL_GetError()); return 1; }
    if (cfg.fullscreen) SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN_DESKTOP);
    SDL_ShowCursor(SDL_DISABLE);   // no mouse pointer over the picture (nothing uses the mouse)
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | (cfg.vsync ? SDL_RENDERER_PRESENTVSYNC : 0));
    if (!ren) ren = SDL_CreateRenderer(win, -1, 0);
    if (!ren) { VP_ERROR("SDL_CreateRenderer: %s", SDL_GetError()); return 1; }

    SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_HAPTIC);
    // testing aid: VP_VIRTUAL_WHEEL="steer,throttle,brake" (raw axis values)
    // attaches a virtual wheel with those axis positions
    if (const char* vw = std::getenv("VP_VIRTUAL_WHEEL")) {
        const int idx = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_WHEEL, 3, 12, 1);
        if (SDL_Joystick* vj = idx >= 0 ? SDL_JoystickOpen(idx) : nullptr) {
            int a[3] = {0, 32767, 32767};
            std::sscanf(vw, "%d,%d,%d", &a[0], &a[1], &a[2]);
            for (int i = 0; i < 3; ++i) SDL_JoystickSetVirtualAxis(vj, i, int16_t(a[i]));
        }
    }
    Wheel wheel(cfg.wheel);
    SDL_GameController* pad = nullptr;
    auto open_devices = [&] {
        wheel.open();
        for (int i = 0; i < SDL_NumJoysticks() && !pad; ++i)
            if (SDL_IsGameController(i) && !is_wheel_device(i, wheel)) pad = SDL_GameControllerOpen(i);
    };
    // the wheel came in without force feedback: restart joystick input
    // through DirectInput (once; later wheels are then read that way too)
    auto relink_wheel = [&] {
        if (directinput || !wheel.present() || wheel.ffb_linked() || cfg.wheel.directinput == 0) return;
        directinput = true;
        VP_INFO("wheel: reopening joysticks through DirectInput for force feedback");
        wheel.close();
        if (pad) { SDL_GameControllerClose(pad); pad = nullptr; }
        for (int i = 0; i < 8 && SDL_WasInit(SDL_INIT_HAPTIC); ++i) SDL_QuitSubSystem(SDL_INIT_HAPTIC);
        for (int i = 0; i < 8 && SDL_WasInit(SDL_INIT_GAMECONTROLLER); ++i) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
        for (int i = 0; i < 8 && SDL_WasInit(SDL_INIT_JOYSTICK); ++i) SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
        use_directinput_hints();
        SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER | SDL_INIT_HAPTIC);
        open_devices();
        VP_INFO("wheel: %s, force feedback %s", wheel.present() ? wheel.name().c_str() : "not found again",
                wheel.ffb_linked() ? "linked" : "still not linked");
    };
    open_devices();
    relink_wheel();

    // ---------------------------------------------------------------- audio device (shared by all games)
    SDL_AudioDeviceID audio_dev = 0;
    int audio_rate = 48000;
    if (cfg.audio) {
        SDL_AudioSpec want{}, have{};
        want.freq = 48000;
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 512;
        audio_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
        if (audio_dev) { audio_rate = have.freq; SDL_PauseAudioDevice(audio_dev, 0); }
        else VP_WARN("no audio device: %s", SDL_GetError());
    }
    bool muted = false;
    const bool fixed_game = !game_id.empty();

  for (;;) { // ---- game selection loop: F4 returns here
    if (!fixed_game) {
        std::vector<const GameEntry*> avail;
        for (auto& g : game_registry())
            if (fs::exists(find_rom("", cfg, g.id))) avail.push_back(&g);
        if (avail.empty()) {
            std::string msg = "No game ROMs found. Put one or more of these MAME ROM zips in the '" + cfg.rom_dir + "' folder:\n\n";
            for (auto& g : game_registry()) msg += std::string(g.id) + ".zip  (" + g.title + ")\n";
            VP_ERROR("%s", msg.c_str());
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Pseudo Scaler 86", msg.c_str(), win);
            break;
        }
        if (avail.size() == 1) game_id = avail[0]->id;
        else {
            game_id = pick_game(win, ren, pad, wheel, cfg, avail);
            if (game_id.empty()) break; // quit from the picker
            relink_wheel(); // a wheel plugged in while picking
        }
    }
    auto game = create_game(game_id);
    if (!game) { VP_ERROR("unknown game '%s' (try --list)", game_id.c_str()); break; }
    const std::string rom = find_rom(fixed_game ? rom_arg : "", cfg, game_id);
    std::string err;
    if (!game->load(rom, err)) {
        VP_ERROR("%s", err.c_str());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Pseudo Scaler 86", (rom + "\n\n" + err).c_str(), win);
        if (fixed_game) break;
        continue;
    }
    cfg.last_game = game_id;
    const GameInfo& gi = game->info();
    // per-game 3D depth / HUD depth / pop-out (the [stereo] values are the defaults)
    const stereo::Settings stereo_defaults = cfg.stereo;
    {
        auto it = cfg.per_game.find(gi.id);
        if (it != cfg.per_game.end()) {
            cfg.stereo.depth = it->second.depth;
            cfg.stereo.hud = it->second.hud;
            cfg.stereo.popout = it->second.popout;
        }
    }
    VP_INFO("%s 3D settings: depth %d, HUD %d%%, pop-out %d%%%s", gi.id.c_str(), cfg.stereo.depth, cfg.stereo.hud,
            cfg.stereo.popout, cfg.per_game.count(gi.id) ? "" : " (defaults)");
    auto remember_game_stereo = [&] {
        cfg.per_game[gi.id] = Config::GameStereo{cfg.stereo.depth, cfg.stereo.hud, cfg.stereo.popout};
    };
    SDL_SetWindowTitle(win, ("Pseudo Scaler 86 - " + gi.title).c_str());

    AudioResampler resampler;
    std::vector<int16_t> audio_in, audio_out;
    if (audio_dev && game->audio_sample_rate() > 0) {
        SDL_ClearQueuedAudio(audio_dev);
        resampler.configure(game->audio_sample_rate(), audio_rate);
        VP_INFO("audio: %d Hz output, game %d Hz", audio_rate, game->audio_sample_rate());
    }
    bool back_to_menu = false;

    Osd osd;
    // short names so messages stay in the lower right corner, clear of the car
    auto mode_short = [](stereo::Mode m) {
        static const char* names[] = {"Off", "Half SBS", "Cross-eye", "Half TAB", "Full SBS", "Anaglyph"};
        const int i = int(m);
        return std::string(i >= 0 && i < 6 ? names[i] : "?");
    };
    if (cfg.stereo.enabled())
        osd.show("3D: " + mode_short(cfg.stereo.mode), 3.0);

    // 3D tuning in single steps, from keys that are easy to find by touch
    // (Page Up/Down, Home/End, keypad +/-) and the gamepad D-pad, so it can
    // be done with a VR headset on.
    auto depth_step = [&](int d) {
        cfg.stereo.depth = std::clamp(cfg.stereo.depth + d, 0, 50);
        remember_game_stereo();
        VP_INFO("stereo depth: %d", cfg.stereo.depth);
        osd.show("3D depth " + std::to_string(cfg.stereo.depth) + (cfg.stereo.enabled() ? "" : " (off)"));
    };
    auto hud_step = [&](int d) {
        cfg.stereo.hud = std::clamp(cfg.stereo.hud + d, 0, 100);
        remember_game_stereo();
        VP_INFO("stereo HUD depth: %d%%", cfg.stereo.hud);
        osd.show("HUD depth " + std::to_string(cfg.stereo.hud) + "%");
    };
    auto popout_step = [&](int d) {
        cfg.stereo.popout = std::clamp(cfg.stereo.popout + d, 0, 200);
        remember_game_stereo();
        VP_INFO("stereo pop-out: %d%%", cfg.stereo.popout);
        osd.show("3D pop-out " + std::to_string(cfg.stereo.popout) + "%");
    };
    float ramp = 0.0f;       // 3D fade-in: 0 = flat, 1 = full depth
    double flat_time = 1.0;  // how long the picture has been flat

    Textures tex;
    Image eye_img[4], packed;
    Resampler scaler[2];
    int last_scale = 3; // render scale in use (for 'auto')
    Inputs in;
    float key_steer = 0.0f, key_stick_y = 0.0f;
    bool gear_high = false, paused = false, running = true, test_held = false;
    const double native_ar = gi.aspect > 0 ? gi.aspect : 4.0 / 3.0; // 4:3 monitors; multi-screen cabinets wider
    // A windowed multi-screen game gets a window of its own shape (restored on F4).
    int saved_w = 0, saved_h = 0;
    if (!cfg.fullscreen && native_ar > 2.0) {
        SDL_GetWindowSize(win, &saved_w, &saved_h);
        SDL_DisplayMode dm{};
        int w = std::max(saved_w, 1536);
        if (SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(win), &dm) == 0) w = std::min(w, dm.w * 9 / 10);
        const bool two = cfg.stereo.mode == stereo::Mode::FullSBS || cfg.stereo.mode == stereo::Mode::HalfSBSCross;
        const int h = int(double(w) / (native_ar * (two ? 2.0 : 1.0)));
        SDL_SetWindowSize(win, w, std::max(h, 200));
        SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }

    const double frame_time = 1.0 / gi.refresh;
    auto last = std::chrono::steady_clock::now();
    double acc = 0.0, fps_t = 0.0;
    int fps_frames = 0;
    int screenshot_no = 0;
    int state_slot = 0;
    auto state_path = [&](int slot) {
        fs::create_directories("states");
        return "states/" + gi.id + "_" + std::to_string(slot) + ".vps";
    };
    long frames_run = 0;
    double last_input_t = 1e9; // seconds since the player last steered or used a pedal
    auto save_slot = [&] {
        const auto data = game->save_state();
        if (FILE* f = std::fopen(state_path(state_slot).c_str(), "wb")) {
            std::fwrite(data.data(), 1, data.size(), f);
            std::fclose(f);
            VP_INFO("saved state slot %d", state_slot); osd.show("Saved state " + std::to_string(state_slot));
        }
    };
    auto load_slot = [&] {
        std::vector<uint8_t> data;
        if (FILE* f = std::fopen(state_path(state_slot).c_str(), "rb")) {
            int c;
            while ((c = std::fgetc(f)) != EOF) data.push_back(uint8_t(c));
            std::fclose(f);
        }
        if (!data.empty() && game->load_state(data)) {
            if (audio_dev) SDL_ClearQueuedAudio(audio_dev);
            VP_INFO("loaded state slot %d", state_slot); osd.show("Loaded state " + std::to_string(state_slot));
        } else {
            VP_WARN("no usable state in slot %d", state_slot); osd.show("Slot " + std::to_string(state_slot) + " empty");
        }
    };

    // ---------------------------------------------------------------- settings menu
    Menu menu;
    auto on_off = [](bool b) { return std::string(b ? "On" : "Off"); };
    std::function<void()> open_menu;
    // ---- Wheel & force feedback page
    auto open_wheel_menu = [&] {
        WheelConfig& w = cfg.wheel;
        std::vector<MenuItem> m;
        auto pct = [](int v) { return std::to_string(v) + "%"; };
        auto step = [](int& v, int d, int lo, int hi, int st) { v = std::clamp(v + d * st, lo, hi); };
        auto axis_text = [&](int a, bool pedal_axis, bool rest_high) -> std::string {
            if (wheel.learning()) return "...";
            if (a < 0) return "none";
            std::string t = "Axis " + std::to_string(a);
            if (wheel.present()) {
                const int v = wheel.axis(a);
                const int p = pedal_axis ? int(std::lround((rest_high ? 32767.0 - v : v + 32768.0) / 655.35)) : int(std::lround(v / 327.67));
                t += "  (" + std::to_string(p) + "%)";
            }
            return t;
        };
        auto btn_text = [&](int b) -> std::string { return b < 0 ? std::string("-") : "Button " + std::to_string(b); };
        auto button_item = [&](const char* label, int& b) {
            m.push_back({label, [&wheel, &b, btn_text] { return wheel.learning() ? std::string("press a button...") : btn_text(b); },
                         [&wheel, &b](int d) { if (d < 0) b = -1; else wheel.learn_button(&b); },
                         [&wheel, &b] { wheel.learn_button(&b); }});
        };
        m.push_back({"Back", {}, {}, [&, pct, step, axis_text] { wheel.cancel_learning(); open_menu(); }});
        m.push_back({"Wheel", [&, pct, step, axis_text] { return wheel.present() ? wheel.name() : std::string("none connected"); }, {}, [&, pct, step, axis_text] {
            wheel.close();
            wheel.open();
            osd.show(wheel.present() ? "Wheel: " + wheel.name() : "No wheel found");
        }, true});
        m.push_back({"Use wheel", [&, pct, step, axis_text] { return on_off(w.enabled); }, [&, pct, step, axis_text](int) {
            w.enabled = !w.enabled;
            if (!w.enabled) { wheel.stop_ffb(pad); wheel.close(); } else wheel.open();
        }, {}});
        m.push_back({"Steering axis (Enter: turn it)", [&, pct, step, axis_text] { return axis_text(w.steer_axis, false, false); },
                     [&, pct, step, axis_text](int d) { step(w.steer_axis, d, 0, 15, 1); }, [&, pct, step, axis_text] { wheel.learn_axis(&w.steer_axis); }});
        m.push_back({"Accelerator (Enter: press it)", [&, pct, step, axis_text] { return axis_text(w.throttle_axis, !w.combined_pedals, w.throttle_rest_high); },
                     [&, pct, step, axis_text](int d) { step(w.throttle_axis, d, -1, 15, 1); }, [&, pct, step, axis_text] { wheel.learn_axis(&w.throttle_axis, &w.throttle_rest_high); }});
        m.push_back({"Brake (Enter: press it)", [&, pct, step, axis_text] { return axis_text(w.brake_axis, true, w.brake_rest_high); },
                     [&, pct, step, axis_text](int d) { step(w.brake_axis, d, -1, 15, 1); }, [&, pct, step, axis_text] { wheel.learn_axis(&w.brake_axis, &w.brake_rest_high); }});
        m.push_back({"Pedals on one axis", [&, pct, step, axis_text] { return on_off(w.combined_pedals); }, [&, pct, step, axis_text](int) { w.combined_pedals = !w.combined_pedals; }, {}});
        m.push_back({"Wheel rotation (driver)", [&, pct, step, axis_text] { return std::to_string(w.rotation) + " deg"; },
                     [&, pct, step, axis_text](int d) { step(w.rotation, d, 180, 1080, 90); }, {}});
        m.push_back({"Steering lock", [&, pct, step, axis_text] { return std::to_string(w.lock) + " deg"; },
                     [&, pct, step, axis_text](int d) { step(w.lock, d, 60, std::max(60, w.rotation), 30); }, {}});
        m.push_back({"Steering sensitivity", [&, pct, step, axis_text] { return pct(w.sensitivity); },
                     [&, pct, step, axis_text](int d) { step(w.sensitivity, d, 25, 400, 5); }, {}});
        m.push_back({"Centre softness (linearity)", [&, pct, step, axis_text] { return w.linearity ? pct(w.linearity) : std::string("linear"); },
                     [&, pct, step, axis_text](int d) { step(w.linearity, d, 0, 100, 10); }, {}});
        m.push_back({"Pedal curve", [&, pct, step, axis_text] { return w.pedal_curve ? pct(w.pedal_curve) : std::string("linear"); },
                     [&, pct, step, axis_text](int d) { step(w.pedal_curve, d, 0, 100, 10); }, {}});
        m.push_back({"Steering dead zone", [&, pct, step, axis_text] { return pct(w.deadzone); }, [&, pct, step, axis_text](int d) { step(w.deadzone, d, 0, 20, 1); }, {}});
        button_item("Gear toggle button", w.btn_gear_toggle);
        m.back().separator_before = true;
        button_item("Low gear button", w.btn_gear_low);
        button_item("High gear button", w.btn_gear_high);
        button_item("Turbo / nitro button", w.btn_turbo);
        button_item("Fire button", w.btn_fire);
        button_item("Fire 2 button", w.btn_fire2);
        button_item("Coin button", w.btn_coin);
        button_item("Start button", w.btn_start);
        button_item("Menu button", w.btn_menu);
        m.push_back({"Force feedback", [&, pct, step, axis_text] { return on_off(w.ffb); }, [&, pct, step, axis_text](int) { w.ffb = !w.ffb; if (!w.ffb) wheel.stop_ffb(pad); }, {}, true});
        m.push_back({"Force feedback device", [&, pct, step, axis_text] { return wheel.present() ? wheel.ffb_short() : std::string(pad ? "pad rumble" : "no wheel"); }, {}, {}});
        m.push_back({"Strength", [&, pct, step, axis_text] { return pct(w.strength); }, [&, pct, step, axis_text](int d) { step(w.strength, d, 0, 100, 5); }, {}});
        m.push_back({"Centring spring", [&, pct, step, axis_text] { return pct(w.centering); }, [&, pct, step, axis_text](int d) { step(w.centering, d, 0, 100, 5); }, {}});
        m.push_back({"Damper", [&, pct, step, axis_text] { return pct(w.damper); }, [&, pct, step, axis_text](int d) { step(w.damper, d, 0, 100, 5); }, {}});
        m.push_back({"Road pull in bends", [&, pct, step, axis_text] { return pct(w.road); }, [&, pct, step, axis_text](int d) { step(w.road, d, 0, 100, 5); }, {}});
        m.push_back({"Rumble (off road, crashes)", [&, pct, step, axis_text] { return pct(w.rumble); }, [&, pct, step, axis_text](int d) { step(w.rumble, d, 0, 100, 5); }, {}});
        m.push_back({"Engine vibration", [&, pct, step, axis_text] { return pct(w.engine); }, [&, pct, step, axis_text](int d) { step(w.engine, d, 0, 100, 5); }, {}});
        m.push_back({"Minimum force", [&, pct, step, axis_text] { return pct(w.min_force); }, [&, pct, step, axis_text](int d) { step(w.min_force, d, 0, 50, 1); }, {}});
        m.push_back({"Reverse force direction", [&, pct, step, axis_text] { return on_off(w.invert); }, [&, pct, step, axis_text](int) { w.invert = !w.invert; }, {}});
        m.push_back({"Test: pull left, then right", {}, {}, [&, pct, step, axis_text] { wheel.test(); }});
        m.push_back({"Test rumble", {}, {}, [&, pct, step, axis_text] { wheel.test_rumble(); }});
        m.push_back({"Back", {}, {}, [&, pct, step, axis_text] { wheel.cancel_learning(); open_menu(); }, true});
        menu.show(std::move(m), true, "WHEEL & FORCE FEEDBACK");
    };
    open_menu = [&] {
        std::vector<MenuItem> m;
        m.push_back({"Resume", {}, {}, [&] { menu.close(); }});
        m.push_back({"3D mode", [&] { return mode_short(cfg.stereo.mode); }, [&](int d) {
            const int n = int(stereo::Mode::Count);
            cfg.stereo.mode = stereo::Mode((int(cfg.stereo.mode) + d + n) % n);
            VP_INFO("stereo: %s", stereo::mode_name(cfg.stereo.mode));
        }, {}, true});
        m.push_back({"3D depth", [&] { return std::to_string(cfg.stereo.depth); }, [&](int d) { depth_step(d * DEPTH_STEP); }, {}});
        m.push_back({"HUD depth", [&] { return std::to_string(cfg.stereo.hud) + "%"; }, [&](int d) { hud_step(d * 10); }, {}});
        m.push_back({"3D pop-out", [&] { return std::to_string(cfg.stereo.popout) + "%"; }, [&](int d) { popout_step(d * 25); }, {}});
        m.push_back({"Reset 3D settings for this game", {}, {}, [&] {
            const Config::GameStereo def;
            cfg.stereo.depth = def.depth; cfg.stereo.hud = def.hud; cfg.stereo.popout = def.popout;
            remember_game_stereo();
            osd.show("3D settings reset");
        }});
        m.push_back({"Render scale", [&] { return cfg.scale ? "x" + std::to_string(cfg.scale) : "Auto (x" + std::to_string(last_scale) + ")"; }, [&](int d) {
            cfg.scale = std::clamp(cfg.scale + d, 0, 8);
        }, {}, true});
        m.push_back({"Fullscreen", [&] { return on_off(cfg.fullscreen); }, [&](int) {
            cfg.fullscreen = !cfg.fullscreen;
            SDL_SetWindowFullscreen(win, cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        }, {}});
        m.push_back({"Volume", [&] { return std::to_string(cfg.volume) + "%"; }, [&](int d) {
            cfg.volume = std::clamp(cfg.volume + d * 10, 0, 100);
        }, {}, true});
        m.push_back({"Sound", [&] { return std::string(muted ? "Muted" : "On"); }, [&](int) { muted = !muted; }, {}});
        if (gi.controls == ControlStyle::Driving)
            m.push_back({"Gear", [&] { return std::string(gear_high ? "High" : "Low"); }, [&](int) { gear_high = !gear_high; }, {}});
        m.push_back({"Wheel & force feedback...", [&] {
            return wheel.present() ? std::string(wheel.has_ffb() ? "wheel + FFB" : "wheel") : std::string(pad ? "pad rumble" : "");
        }, {}, [&] { open_wheel_menu(); }, true});
        m.push_back({"State slot", [&] { return std::to_string(state_slot); }, [&](int d) { state_slot = (state_slot + d + 10) % 10; }, {}, true});
        m.push_back({"Save state", {}, {}, [&] { save_slot(); menu.close(); }});
        m.push_back({"Load state", {}, {}, [&] { load_slot(); menu.close(); }});
        m.push_back({"Reset game", {}, {}, [&] { game->reset(); osd.show("Reset"); menu.close(); }, true});
        if (!fixed_game)
            m.push_back({"Back to game selection", {}, {}, [&] { back_to_menu = true; running = false; menu.close(); }});
        m.push_back({"Quit", {}, {}, [&] { running = false; menu.close(); }});
        menu.show(std::move(m));
        if (audio_dev) SDL_ClearQueuedAudio(audio_dev);
    };
    bool menu_stick_centered = true;

    while (running) {
        // ---------------------------------------------------------------- events
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) { running = false; continue; }
            if (ev.type == SDL_CONTROLLERDEVICEADDED && !pad && !is_wheel_device(ev.cdevice.which, wheel)) {
                pad = SDL_GameControllerOpen(ev.cdevice.which);
                continue;
            }
            if (ev.type == SDL_JOYDEVICEADDED && !wheel.present() && cfg.wheel.enabled) {
                wheel.open();
                relink_wheel();
                if (wheel.present()) osd.show("Wheel: " + wheel.name());
                continue;
            }
            if (ev.type == SDL_JOYDEVICEREMOVED && wheel.present() && ev.jdevice.which == wheel.instance()) {
                wheel.close();
                osd.show("Wheel disconnected");
                continue;
            }
            switch (wheel.on_event(ev, menu.open())) {
                case Wheel::Action::Menu: if (menu.open()) menu.close(); else open_menu(); continue;
                case Wheel::Action::MenuUp: menu.up(); continue;
                case Wheel::Action::MenuDown: menu.down(); continue;
                case Wheel::Action::MenuLeft: menu.left(); continue;
                case Wheel::Action::MenuRight: menu.right(); continue;
                case Wheel::Action::MenuSelect: menu.enter(); continue;
                case Wheel::Action::GearToggle: if (gi.controls == ControlStyle::Driving) { gear_high = !gear_high; osd.show(gear_high ? "High gear" : "Low gear", 1.2); } continue;
                case Wheel::Action::GearLow: if (gear_high) { gear_high = false; osd.show("Low gear", 1.2); } continue;
                case Wheel::Action::GearHigh: if (!gear_high) { gear_high = true; osd.show("High gear", 1.2); } continue;
                default: break;
            }
            // Back + Start together (Guide is often taken by the system)
            const bool pad_menu_combo = ev.type == SDL_CONTROLLERBUTTONDOWN && pad &&
                ((ev.cbutton.button == SDL_CONTROLLER_BUTTON_START && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK)) ||
                 (ev.cbutton.button == SDL_CONTROLLER_BUTTON_BACK && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START)));
            if (menu.open()) {
                if (ev.type == SDL_KEYDOWN) {
                    switch (ev.key.keysym.sym) {
                    case SDLK_UP: menu.up(); break;
                    case SDLK_DOWN: menu.down(); break;
                    case SDLK_LEFT: menu.left(); break;
                    case SDLK_RIGHT: menu.right(); break;
                    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: if (!ev.key.repeat) menu.enter(); break;
                    case SDLK_ESCAPE: case SDLK_TAB: case SDLK_BACKSPACE:
                        if (ev.key.repeat) break;
                        if (wheel.learning()) wheel.cancel_learning();
                        else menu.close();
                        break;
                    default: break;
                    }
                } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
                    switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_DPAD_UP: menu.up(); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: menu.down(); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: menu.left(); break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: menu.right(); break;
                    case SDL_CONTROLLER_BUTTON_A: menu.enter(); break;
                    case SDL_CONTROLLER_BUTTON_B: case SDL_CONTROLLER_BUTTON_GUIDE: menu.close(); break;
                    case SDL_CONTROLLER_BUTTON_START: case SDL_CONTROLLER_BUTTON_BACK: if (pad_menu_combo) menu.close(); break;
                    default: break;
                    }
                } else if (ev.type == SDL_CONTROLLERAXISMOTION &&
                           (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY || ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX)) {
                    if (std::abs(ev.caxis.value) < 8000) menu_stick_centered = true;
                    else if (menu_stick_centered && std::abs(ev.caxis.value) > 20000) {
                        menu_stick_centered = false;
                        const bool neg = ev.caxis.value < 0;
                        if (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) { if (neg) menu.up(); else menu.down(); }
                        else { if (neg) menu.left(); else menu.right(); }
                    }
                }
                continue;
            }
            if ((ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE) || pad_menu_combo ||
                (ev.type == SDL_KEYDOWN && !ev.key.repeat && (ev.key.keysym.sym == SDLK_ESCAPE || ev.key.keysym.sym == SDLK_TAB))) {
                open_menu();
                continue;
            }
            if (false) {}
            else if (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_B && gi.controls == ControlStyle::Driving) { gear_high = !gear_high; osd.show(gear_high ? "High gear" : "Low gear", 1.2); }
            else if (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_UP) depth_step(+DEPTH_STEP);
            else if (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_DOWN) depth_step(-DEPTH_STEP);
            else if (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) popout_step(+25);
            else if (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) popout_step(-25);
            else if (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) hud_step(+10);
            else if (ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_DPAD_LEFT) hud_step(-10);
            else if (ev.type == SDL_KEYDOWN && ev.key.repeat &&
                     (ev.key.keysym.sym == SDLK_PAGEUP || ev.key.keysym.sym == SDLK_PAGEDOWN)) {
                depth_step(ev.key.keysym.sym == SDLK_PAGEUP ? +DEPTH_STEP : -DEPTH_STEP); // hold to keep stepping
            }
            else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                const auto k = ev.key.keysym.sym;
                const bool shift = (ev.key.keysym.mod & KMOD_SHIFT) != 0;
                const bool alt = (ev.key.keysym.mod & KMOD_ALT) != 0;
                if (k == SDLK_SPACE && gi.controls == ControlStyle::Driving) { gear_high = !gear_high; osd.show(gear_high ? "High gear" : "Low gear", 1.2); }
                else if (k == SDLK_p) { paused = !paused; osd.show(paused ? "Paused" : "Resumed", paused ? 3600.0 : 1.0); }
                else if (k == SDLK_m) { muted = !muted; osd.show(muted ? "Sound muted" : "Sound on"); }
                else if (k == SDLK_MINUS) { cfg.volume = std::max(0, cfg.volume - 10); VP_INFO("volume %d", cfg.volume); osd.show("Volume " + std::to_string(cfg.volume) + "%"); }
                else if (k == SDLK_EQUALS) { cfg.volume = std::min(100, cfg.volume + 10); VP_INFO("volume %d", cfg.volume); osd.show("Volume " + std::to_string(cfg.volume) + "%"); }
                else if (k == SDLK_F3) { game->reset(); osd.show("Reset"); }
                else if (k == SDLK_F4 && !fixed_game) { back_to_menu = true; running = false; }
                else if (k == SDLK_F6) { state_slot = (state_slot + 1) % 10; VP_INFO("state slot %d", state_slot); osd.show("State slot " + std::to_string(state_slot)); }
                else if (k == SDLK_F5) save_slot();
                else if (k == SDLK_F7) load_slot();
                else if (k == SDLK_PAGEUP || k == SDLK_KP_PLUS) depth_step(+DEPTH_STEP);
                else if (k == SDLK_PAGEDOWN || k == SDLK_KP_MINUS) depth_step(-DEPTH_STEP);
                else if (k == SDLK_INSERT) popout_step(+25);
                else if (k == SDLK_DELETE) popout_step(-25);
                else if (k == SDLK_HOME) hud_step(+10);
                else if (k == SDLK_END) hud_step(-10);
                else if (k == SDLK_F12 && !shift) {
                    cfg.stereo.mode = stereo::Mode((int(cfg.stereo.mode) + 1) % int(stereo::Mode::Count));
                    VP_INFO("stereo: %s", stereo::mode_name(cfg.stereo.mode)); osd.show("3D: " + mode_short(cfg.stereo.mode));
                } else if (k == SDLK_F12 && shift) {
                    static const int steps[] = {4, 6, 8, 10, 12, 16, 20, 24, 32};
                    int nv = steps[0];
                    for (int s : steps) if (s > cfg.stereo.depth) { nv = s; break; }
                    cfg.stereo.depth = (cfg.stereo.depth >= 32) ? steps[0] : nv;
                    remember_game_stereo();
                    VP_INFO("stereo depth: %d", cfg.stereo.depth); osd.show("3D depth " + std::to_string(cfg.stereo.depth));
                } else if (k == SDLK_F10) {
                    cfg.stereo.popout = (cfg.stereo.popout >= 100) ? 0 : cfg.stereo.popout + 25;
                    remember_game_stereo();
                    VP_INFO("stereo pop-out: %d%%", cfg.stereo.popout); osd.show("3D pop-out " + std::to_string(cfg.stereo.popout) + "%");
                } else if (k == SDLK_F8) {
                    cfg.scale = (cfg.scale + 1) % 5; // auto, 1-4
                    VP_INFO("render scale: %d", cfg.scale); osd.show(cfg.scale ? "Render scale x" + std::to_string(cfg.scale) : "Render scale auto");
                } else if (k == SDLK_F11 || (k == SDLK_RETURN && alt)) {
                    cfg.fullscreen = !cfg.fullscreen;
                    SDL_SetWindowFullscreen(win, cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                } else if (k == SDLK_F9) {
                    char name[64];
                    std::snprintf(name, sizeof name, "ps86_%03d.png", screenshot_no++);
                    if (cfg.stereo.enabled()) stereo::compose(cfg.stereo.mode == stereo::Mode::Anaglyph ? stereo::Mode::Anaglyph
                                                                                                         : stereo::Mode::FullSBS,
                                                              eye_img[0], eye_img[1], packed);
                    write_png(name, cfg.stereo.enabled() ? packed : eye_img[0]);
                    VP_INFO("saved %s", name); osd.show("Screenshot saved");
                }
            }
        }

        // ---------------------------------------------------------------- input
        const Uint8* ks = SDL_GetKeyboardState(nullptr);
        auto now = std::chrono::steady_clock::now();
        double dt = std::chrono::duration<double>(now - last).count();
        last = now;
        dt = std::min(dt, 0.25);

        const int dir = (ks[SDL_SCANCODE_RIGHT] ? 1 : 0) - (ks[SDL_SCANCODE_LEFT] ? 1 : 0);
        if (dir) key_steer = std::clamp(key_steer + float(dir) * cfg.steer_speed * float(dt), -1.0f, 1.0f);
        else {
            const float back = cfg.steer_speed * 2.0f * float(dt);
            key_steer = std::fabs(key_steer) <= back ? 0.0f : key_steer - std::copysign(back, key_steer);
        }
        const bool flight = gi.controls == ControlStyle::Flight;
        const int vdir = (ks[SDL_SCANCODE_DOWN] ? 1 : 0) - (ks[SDL_SCANCODE_UP] ? 1 : 0);
        if (flight && vdir) key_stick_y = std::clamp(key_stick_y + float(vdir) * cfg.steer_speed * float(dt), -1.0f, 1.0f);
        else {
            const float back = cfg.steer_speed * 2.0f * float(dt);
            key_stick_y = std::fabs(key_stick_y) <= back ? 0.0f : key_stick_y - std::copysign(back, key_stick_y);
        }
        in = Inputs{};
        in.steer = key_steer;
        in.accel = (ks[SDL_SCANCODE_UP] || ks[SDL_SCANCODE_Z]) ? 1.0f : 0.0f;
        in.brake = (ks[SDL_SCANCODE_DOWN] || ks[SDL_SCANCODE_X]) ? 1.0f : 0.0f;
        in.turbo = ks[SDL_SCANCODE_LSHIFT] || ks[SDL_SCANCODE_C];
        in.coin1 = ks[SDL_SCANCODE_5];
        in.coin2 = ks[SDL_SCANCODE_6];
        in.start1 = ks[SDL_SCANCODE_1];
        in.service = ks[SDL_SCANCODE_9];
        test_held = ks[SDL_SCANCODE_F2];
        in.test = test_held;
        if (pad) {
            const int lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
            if (std::abs(lx) > cfg.deadzone)
                in.steer = std::clamp(float(lx - std::copysign(cfg.deadzone, lx)) / float(32767 - cfg.deadzone), -1.0f, 1.0f);
            in.accel = std::max(in.accel, SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) / 32767.0f);
            in.brake = std::max(in.brake, SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) / 32767.0f);
            in.turbo = in.turbo || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A);
            in.coin1 = in.coin1 || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK);
            in.start1 = in.start1 || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START);
        }
        if (!menu.open()) wheel.read(in);
        wheel.poll_learning();
        in.gear_high = gear_high;
        // driving games with a gun (S.C.I.): Left Ctrl / V or the X button
        in.fire = ks[SDL_SCANCODE_LCTRL] || ks[SDL_SCANCODE_V] ||
                  (pad && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_X));
        if (flight) {
            // Flight stick games: arrows / left stick move the craft, Z, Left Ctrl,
            // Space, A or RT fire; X, Left Alt, X button or LT is the second button.
            in.stick_y = key_stick_y;
            in.fire = ks[SDL_SCANCODE_Z] || ks[SDL_SCANCODE_LCTRL] || ks[SDL_SCANCODE_SPACE];
            in.fire2 = ks[SDL_SCANCODE_X] || ks[SDL_SCANCODE_LALT];
            if (pad) {
                const int ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
                if (std::abs(ly) > cfg.deadzone)
                    in.stick_y = std::clamp(float(ly - std::copysign(cfg.deadzone, ly)) / float(32767 - cfg.deadzone), -1.0f, 1.0f);
                in.fire = in.fire || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A) ||
                          SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000;
                in.fire2 = in.fire2 || SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_X) ||
                           SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000;
            }
            if (cfg.invert_y) in.stick_y = -in.stick_y;
            in.accel = in.brake = 0.0f;
            // third button (Aqua Jack): Left Shift / C, or B / Y on a pad
            in.turbo = ks[SDL_SCANCODE_LSHIFT] || ks[SDL_SCANCODE_C] ||
                       (pad && (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_B) ||
                                SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_Y)));
        }

        // ---------------------------------------------------------------- emulate
        if (menu.open()) in = Inputs{};
        if (!paused && !menu.open()) {
            acc += dt;
            int steps = 0;
            while (acc >= frame_time && steps < 4) {
                game->run_frame(in);
                ++frames_run;
                acc -= frame_time;
                ++steps;
            }
            if (steps == 4) acc = 0.0;
        }

        // ---------------------------------------------------------------- audio out
        audio_in.clear();
        game->take_audio(audio_in);
        if (audio_dev) {
            const int target = audio_rate * cfg.latency_ms / 1000;
            int queued = int(SDL_GetQueuedAudioSize(audio_dev) / 4);
            if (queued > target * 4) { SDL_ClearQueuedAudio(audio_dev); queued = 0; }
            if (!paused && !menu.open() && !audio_in.empty()) {
                audio_out.clear();
                resampler.process(audio_in, audio_out, queued, target, muted ? 0.0f : cfg.volume / 100.0f);
                SDL_QueueAudio(audio_dev, audio_out.data(), Uint32(audio_out.size() * sizeof(int16_t)));
            }
        }

        // ---------------------------------------------------------------- render
        game->begin_render(cfg.stereo);
        // force feedback: forces from the game only while someone is playing
        if (std::fabs(in.steer) > 0.08f || in.accel > 0.1f || in.brake > 0.1f) last_input_t = 0.0;
        else last_input_t += dt;
        wheel.update_ffb(game->feedback(), paused || menu.open(), last_input_t < 30.0, pad, float(dt));
        const bool stereo_on = cfg.stereo.enabled() && !game->frame_is_flat();
        // Ease into 3D over about a second whenever it starts (switching it on,
        // leaving the title / map screens) so the eyes are not asked to jump to
        // full separation at once. Brief flat moments do not restart it.
        if (stereo_on) {
            flat_time = 0.0;
            ramp = std::min(1.0f, ramp + float(dt) / 1.2f);
        } else if ((flat_time += dt) > 0.5) {
            ramp = 0.0f;
        }
        stereo::Settings eff = cfg.stereo;
        eff.strength = ramp * ramp * (3.0f - 2.0f * ramp); // smoothstep
        RenderOptions o;
        float hud_shift[2] = {0.0f, 0.0f}; // native pixels, left and right eye

        // Layout first: every eye image is resampled on the CPU to exactly the
        // rectangle it fills, so the GPU copies it 1:1 (sharp, no shimmer).
        int ww, wh;
        SDL_GetRendererOutputSize(ren, &ww, &wh);
        const stereo::Mode mode = cfg.stereo.mode;
        SDL_Rect ra{0, 0, 0, 0}, rb{0, 0, 0, 0};
        float xsq = 1.0f, ysq = 1.0f; // squeeze of each eye (half SBS / TAB)
        if (mode == stereo::Mode::Off || mode == stereo::Mode::Anaglyph) {
            ra = fit(ww, wh, native_ar);
        } else if (mode == stereo::Mode::HalfTAB) {
            const SDL_Rect r = fit(ww, wh, native_ar);
            ra = {r.x, r.y, r.w, r.h / 2};
            rb = {r.x, r.y + r.h / 2, r.w, r.h / 2};
            ysq = 0.5f;
        } else {
            const bool full = mode == stereo::Mode::FullSBS || mode == stereo::Mode::HalfSBSCross;
            const SDL_Rect r = fit(ww, wh, full ? native_ar * 2.0 : native_ar);
            ra = {r.x, r.y, r.w / 2, r.h};
            rb = {r.x + r.w / 2, r.y, r.w / 2, r.h};
            xsq = full ? 1.0f : 0.5f;
        }
        const bool two_eyes = mode != stereo::Mode::Off && mode != stereo::Mode::Anaglyph;
        {
            // auto: the smallest whole multiple of the native picture that is at
            // least as big as the eye on screen (the final resample only shrinks)
            const int nw = std::max(1, gi.native_width), nh = std::max(1, gi.native_height);
            const int need = int(std::ceil(std::max(double(ra.w) / nw, double(ra.h) / nh) - 0.02));
            last_scale = std::clamp(need, 1, 4);
            o.scale = cfg.scale > 0 ? cfg.scale : last_scale;
        }

        if (stereo_on) {
            RenderOptions o2 = o;
            o.eye = stereo::make_eye(eff, -1);
            o2.eye = stereo::make_eye(eff, +1);
            hud_shift[0] = o.eye.shift(o.eye.inv_hud);
            hud_shift[1] = o2.eye.shift(o2.eye.inv_hud);
            // eye_img[0] / [1] are the left / right eye; [2] / [3] their scaled copies
            std::thread t([&] {
                game->render(o2, eye_img[1]);
                if (two_eyes) scaler[1].run(eye_img[1], rb.w, rb.h, eye_img[3], cfg.smooth);
            });
            game->render(o, eye_img[0]);
            if (two_eyes) scaler[0].run(eye_img[0], ra.w, ra.h, eye_img[2], cfg.smooth);
            t.join();
        } else {
            game->render(o, eye_img[0]);
            eye_img[1] = eye_img[0];
            if (two_eyes) {
                scaler[0].run(eye_img[0], ra.w, ra.h, eye_img[2], cfg.smooth);
                eye_img[3] = eye_img[2];
            }
        }

        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        osd.tick(dt);
        if (!two_eyes) {
            const Image* src = &eye_img[0];
            if (mode == stereo::Mode::Anaglyph) { stereo::compose(mode, eye_img[0], eye_img[1], packed); src = &packed; }
            scaler[0].run(*src, ra.w, ra.h, eye_img[2], cfg.smooth);
            tex.ensure(ren, ra.w, ra.h);
            tex.upload(0, eye_img[2]);
            SDL_RenderCopy(ren, tex.t[0], nullptr, &ra);
            osd.draw(SdlPainter{ren}, ra); // anaglyph: one image for both colours, on the screen plane
            menu.draw(SdlPainter{ren}, ra);
        } else {
            tex.ensure(ren, ra.w, ra.h);
            tex.upload(0, eye_img[2]);
            tex.upload(1, eye_img[3]);
            SDL_Texture* first = tex.t[0];
            SDL_Texture* second = tex.t[1];
            float sh_first = hud_shift[0], sh_second = hud_shift[1];
            if (mode == stereo::Mode::HalfSBSCross) { std::swap(first, second); std::swap(sh_first, sh_second); }
            const float nw = float(gi.native_width > 0 ? gi.native_width : eye_img[0].w);
            SDL_RenderCopy(ren, first, nullptr, &ra);
            SDL_RenderCopy(ren, second, nullptr, &rb);
            // squeezed like the picture, at the HUD's depth
            osd.draw(SdlPainter{ren}, ra, xsq, ysq, sh_first * ra.w / nw);
            osd.draw(SdlPainter{ren}, rb, xsq, ysq, sh_second * rb.w / nw);
            menu.draw(SdlPainter{ren}, ra, xsq, ysq, sh_first * ra.w / nw);
            menu.draw(SdlPainter{ren}, rb, xsq, ysq, sh_second * rb.w / nw);
        }
        static bool shot_menu = std::getenv("VP_SHOT_MENU") != nullptr; // testing: capture with the menu open
        if (shot_frame >= 0 && frames_run >= shot_frame && shot_menu && !menu.open()) {
            if (std::string(std::getenv("VP_SHOT_MENU")) == "wheel") open_wheel_menu(); else open_menu();
            shot_menu = false;
        }
        else if (shot_frame >= 0 && frames_run >= shot_frame) {
            Image shot;
            shot.resize(ww, wh);
            SDL_RenderReadPixels(ren, nullptr, SDL_PIXELFORMAT_ABGR8888, shot.px.data(), ww * 4);
            write_png(shot_file, shot);
            VP_INFO("captured window (%dx%d) to %s after %ld frames", ww, wh, shot_file.c_str(), frames_run);
            running = false;
        }
        SDL_RenderPresent(ren);
        if (!cfg.vsync) SDL_Delay(1);

        // ---------------------------------------------------------------- title / fps
        ++fps_frames;
        fps_t += dt;
        if (fps_t >= 1.0) {
            char title[256];
            std::snprintf(title, sizeof title, "Pseudo Scaler 86 - %s  |  %.0f fps  |  x%d%s  |  3D: %s, depth %d%s%s",
                          gi.title.c_str(), fps_frames / fps_t, cfg.scale ? cfg.scale : last_scale, cfg.scale ? "" : " auto", stereo::mode_name(cfg.stereo.mode),
                          cfg.stereo.depth, paused ? "  |  PAUSED" : (muted ? "  |  MUTED" : ""), gear_high ? "  |  HI gear" : "  |  LO gear");
            SDL_SetWindowTitle(win, title);
            fps_frames = 0;
            fps_t = 0.0;
        }
    }

    // this game's settings stay in its own section; the next game starts from the defaults
    cfg.stereo.depth = stereo_defaults.depth;
    cfg.stereo.hud = stereo_defaults.hud;
    cfg.stereo.popout = stereo_defaults.popout;
    if (saved_w > 0 && !cfg.fullscreen) {
        SDL_SetWindowSize(win, saved_w, saved_h);
        SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
    if (!back_to_menu) break;
  } // game selection loop

    if (audio_dev) SDL_CloseAudioDevice(audio_dev);
    cfg.save(CONFIG_FILE);
    wheel.stop_ffb(pad);
    wheel.close();
    if (pad) SDL_GameControllerClose(pad);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
