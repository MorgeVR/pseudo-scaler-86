// Pseudo Scaler 86 - frontend settings (ps86.ini)
#pragma once
#include <map>
#include <string>

#include "video/stereo.h"

namespace vp {

// Steering wheel / joystick device and force feedback ([wheel], [ffb])
struct WheelConfig {
    bool enabled = true;          // use a wheel (or other joystick that is not a gamepad) when one is connected
    std::string device;           // part of the device name to prefer; empty = first wheel
    int steer_axis = 0;
    int throttle_axis = 1;        // -1 = none
    int brake_axis = 2;           // -1 = none
    bool combined_pedals = false; // throttle and brake on one axis (throttle_axis): one direction each
    bool throttle_rest_high = true; // pedal released = +32767 (most wheels); learned by "detect"
    bool brake_rest_high = true;
    int rotation = 900;           // the wheel's full rotation as set in its driver (degrees)
    int lock = 270;               // degrees of wheel turn (lock to lock) for the game's full lock
    int deadzone = 0;             // % of the steering range around the centre
    int sensitivity = 100;        // steering sensitivity, % (scales the lock)
    int linearity = 0;            // 0 linear; higher = gentler around the centre, quicker near full lock
    int pedal_curve = 0;          // 0 linear; higher = finer control at the top of the pedals
    // buttons (-1 = not assigned)
    int btn_gear_toggle = -1, btn_gear_low = -1, btn_gear_high = -1;
    int btn_turbo = -1, btn_fire = -1, btn_fire2 = -1, btn_coin = -1, btn_start = -1, btn_menu = -1;
    // force feedback, % (also rumble on gamepads)
    bool ffb = true;
    int strength = 70;            // overall
    int centering = 50;           // centring spring (stiffer with speed)
    int damper = 15;              // resistance to fast turns
    int road = 50;                // pull of the bends
    int rumble = 60;              // off the road, crashes
    int engine = 0;               // engine vibration
    int min_force = 0;
    int directinput = 1;          // Windows: read wheels through DirectInput (0 never, 1 when needed for FFB, 2 always)            // lift small forces above the wheel's dead spot (gear-driven wheels)
    bool invert = false;          // reverse the direction of the forces
};

// VR (headset) settings ([vr])
struct VrConfig {
    int steering = 0;          // 0 two-hand wheel, 1 one-hand tilt, 2 thumbstick
    int lock = 270;            // two-hand wheel: degrees of turn lock to lock for the game's full lock
    int tilt = 120;            // one-hand tilt: degrees of roll lock to lock
    int smoothing = 20;        // steering smoothing, % (0 = raw)
    int deadzone = 2;          // % of the steering range around the centre
    bool left_hand = false;    // one-hand tilt / thumbstick: steer with the left controller
    int haptics = 70;          // controller vibration, %
    int screen_width = 300;    // virtual screen width, cm
    int screen_distance = 250; // cm from the eyes
    int screen_height = 0;     // cm above (+) or below (-) eye level
    int depth = 100;           // 3D depth, % of true infinity on the virtual screen
    int scale = 0;             // render scale, 0 = auto
};

struct Config {
    // video
    int  scale = 0;           // internal render scale (1-8), 0 = auto: just enough for the screen
    bool fullscreen = true;     // starts fullscreen (F11 / Alt+Enter toggles, remembered)
    bool vsync = true;
    bool smooth = true;       // linear filtering when scaling to the window
    int  window_scale = 3;    // initial window size in native pixels x this
    // stereo: mode is shared; depth / HUD / pop-out in 'stereo' are the
    // defaults for games that have no settings of their own yet
    stereo::Settings stereo;
    struct GameStereo { int depth = 28, hud = 60, popout = 25; };
    std::map<std::string, GameStereo> per_game;   // [game.<id>] sections
    // audio
    bool audio = true;
    int  volume = 80;         // 0-100
    int  latency_ms = 60;     // target audio queue
    // input
    float steer_speed = 4.0f; // keyboard steering ramp (full lock per second x this)
    int  deadzone = 4000;     // gamepad stick deadzone (0-32767)
    bool invert_y = false;    // flight games: pull back to climb
    WheelConfig wheel;
    VrConfig vr;
    // paths
    std::string rom_dir = "roms";
    std::string last_game;    // preselected in the game picker

    bool load(const std::string& path);
    bool save(const std::string& path) const;
};

} // namespace vp
