// Pseudo Scaler 86 - VR application core (shared by the PC VR program and the
// Quest app).
//
// Runs the game, the game picker and the settings menus on a worker thread
// and produces one picture per eye: the game rendered for that eye (its own
// layered depth), with the menu and messages drawn in at the HUD's depth.
// The headset side (OpenXR) shows each eye's picture on a world-locked
// virtual screen, reads the controllers and plays the vibration; it never
// waits for the game, so head tracking stays smooth whatever the game costs.
#pragma once
#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "frontend/config.h"
#include "game.h"
#include "video/image.h"
#include "vr/vr_input.h"

namespace vp::vr {

// Sound output of the platform (SDL queue on the PC, AAudio on the Quest).
struct AudioSink {
    virtual ~AudioSink() = default;
    virtual int rate() const = 0;
    virtual int queued_frames() const = 0;           // stereo frames waiting
    virtual void push(const int16_t* samples, size_t frames) = 0;
    virtual void clear() = 0;
};

struct Platform {
    std::string name;            // "PC VR" / "Quest"
    std::string rom_dir;         // where the ROM zips are
    std::string extra_rom_dir;   // also searched (may be empty)
    std::string data_dir;        // ps86.ini and states/
    AudioSink* audio = nullptr;
    int auto_scale = 4;          // render scale for "auto"
    bool flip_y = true;          // eye images bottom row first (OpenGL textures)
    bool can_quit = true;
};

// Keyboard / gamepad / wheel input the platform reads itself (the PC).
struct ExternalInput {
    bool present = false;
    Inputs in;                   // merged with the controllers (largest wins)
    int gear_event = 0;          // gear lever moved: +1 high, -1 low, 2 toggle (kept until the next game frame)
};

enum class MenuKey { Toggle, Up, Down, Left, Right, Enter, Back };

struct ScreenGeometry {
    float width = 3.0f, distance = 2.5f, height = 0.0f;  // metres
    float aspect = 4.0f / 3.0f;                            // width / height of the picture
};

class VrApp {
public:
    VrApp(Config& cfg, Platform platform, std::string config_path);
    ~VrApp();

    void start();
    void stop();

    // ---- from the headset thread
    void set_controllers(const ControllerState& cs, Vec3 screen_forward);
    void set_external(const ExternalInput& e);   // gear events add up until used
    void push_key(MenuKey k);
    void set_focus(bool focused);              // false: headset off / system menu: pause
    // The newest pair of eye pictures; false when nothing newer than 'serial'.
    bool take_frame(uint64_t& serial, Image& left, Image& right);
    ScreenGeometry screen() const;
    bool take_recenter();                      // the screen should be placed in front of the head again
    void haptics(float out[2]) const;          // vibration amplitude per hand, 0..1
    Feedback feedback() const;                 // for a wheel's force feedback (PC)
    bool playing() const { return playing_.load(); }          // a game is loaded
    bool menu_open() const { return menu_open_.load(); }
    bool quit_requested() const { return quit_.load(); }

private:
    void run();
    void open_picker();
    void open_menu();
    void open_controls();
    void load_game(const std::string& id);
    void unload_game();
    std::string find_rom(const std::string& id) const;
    void controller_inputs(const ControllerState& cs, float dt, Inputs& in);
    void menu_nav(const ControllerState& cs, float dt);
    void handle_key(MenuKey k);
    void render_frame(float dt);
    void update_haptics(const Feedback& fb, float dt);
    void save_config();
    float separation_px(float ipd) const;

    Config& cfg_;
    Platform pf_;
    std::string config_path_;

    // shared with the headset thread
    mutable std::mutex mu_;
    ControllerState cs_;
    Vec3 forward_{0, 0, -1};
    ExternalInput ext_;
    std::deque<MenuKey> keys_;
    bool focused_ = true;
    Image out_[2];
    uint64_t out_serial_ = 0;
    bool recenter_ = true;
    float haptic_[2] = {0, 0};
    Feedback fb_;
    std::atomic<bool> playing_{false}, quit_{false}, stop_{false}, menu_open_{true};
    std::thread worker_;

    struct State;
    std::unique_ptr<State> st_;   // worker-only state (menu, game, steering...)
};

} // namespace vp::vr
