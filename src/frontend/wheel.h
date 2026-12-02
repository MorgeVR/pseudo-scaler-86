// Pseudo Scaler 86 - steering wheels and force feedback.
//
// A wheel (or any joystick SDL does not treat as a gamepad) is read as raw
// axes and buttons: steering with a configurable lock (how many degrees of
// your wheel make the game's full lock), separate or combined pedals and
// assignable buttons. Force feedback is built from what the game reports
// (speed, the bend ahead, where the car is on the road): a centring spring
// that stiffens with speed, a damper, a pull in the bends, and rumble off
// the road and in crashes. Wheels get SDL haptic effects (spring / damper
// done in software when the wheel only has constant force); gamepads get
// the rumble on their motors.
#pragma once
#include <cstdint>
#include <SDL.h>

#include <string>

#include "frontend/config.h"
#include "game.h"

namespace vp {

class Wheel {
public:
    explicit Wheel(WheelConfig& cfg) : cfg_(cfg) {}
    ~Wheel() { close(); }

    // Open the configured / first wheel. Safe to call again (hotplug).
    void open();
    void close();
    bool present() const { return js_ != nullptr; }
    bool has_ffb() const { return haptic_ != nullptr; }
    // true when SDL drives the wheel's force feedback through the same
    // device it reads the wheel from (on Windows: DirectInput)
    bool ffb_linked() const { return js_ && SDL_JoystickIsHaptic(js_) == 1; }
    const std::string& name() const { return name_; }
    SDL_JoystickID instance() const { return id_; }
    int num_axes() const;
    int num_buttons() const;
    int axis(int a) const;        // raw value, 0 if out of range

    // Events from the wheel. Returns what a button / hat press asks for.
    enum class Action { None, GearToggle, GearLow, GearHigh, Menu, MenuUp, MenuDown, MenuLeft, MenuRight, MenuSelect };
    Action on_event(const SDL_Event& ev, bool menu_open);

    // Learning: the next button press (or a large axis movement) is stored
    // in the given setting. Returns a prompt while learning.
    void learn_button(int* target) { learn_btn_ = target; learn_axis_ = nullptr; learn_t0_ = SDL_GetTicks(); }
    void learn_axis(int* target, bool* rest_high = nullptr);
    bool learning() const { return learn_btn_ || learn_axis_; }
    void cancel_learning() { learn_btn_ = nullptr; learn_axis_ = nullptr; learn_rest_ = nullptr; }
    void poll_learning();         // axis learning runs from the state, call once per frame

    // Merge the wheel into the inputs (steering, pedals, held buttons).
    void read(Inputs& in);
    float steer() const { return steer_; } // last steering position, -1..1 of the game's lock

    // Force feedback, once per emulated frame. 'paused' keeps only the spring.
    void update_ffb(const Feedback& fb, bool paused, bool player_active, SDL_GameController* pad, float dt);
    void stop_ffb(SDL_GameController* pad);
    std::string ffb_caps() const;
    // what happened when force feedback was set up / last failed (menu, log)
    const std::string& ffb_status() const { return ffb_status_; }
    std::string ffb_short() const { return !haptic_ ? "not found" : ffb_error_ ? "error, see ps86.log" : "found"; }
    void test() { test_t_ = 2.0f; } // pull left for a second, then right
    void test_rumble() { test_rumble_t_ = 1.5f; }

private:
    float pedal(int axis, bool rest_high) const;
    void set_effect(int& id, SDL_HapticEffect& e, bool& running, const char* what);
    void open_haptic();
    void set_direction(SDL_HapticDirection& d, int dir_type) const;

    WheelConfig& cfg_;
    SDL_Joystick* js_ = nullptr;
    SDL_Haptic* haptic_ = nullptr;
    SDL_JoystickID id_ = -1;
    std::string name_;
    unsigned caps_ = 0;
    std::string ffb_status_ = "no wheel";
    int dir_type_ = -1;           // direction encoding the driver accepted (-1: not found yet)
    int fail_count_ = 0;
    bool ffb_error_ = false;
    float steer_ = 0.0f, last_steer_ = 0.0f;

    // effects
    int spring_id_ = -1, damper_id_ = -1, const_id_ = -1, sine_id_ = -1;
    bool spring_on_ = false, damper_on_ = false, const_on_ = false, sine_on_ = false;
    int last_spring_ = -1, last_damper_ = -1, last_const_ = 1 << 20, last_sine_ = -1, last_period_ = -1;

    // derived signals
    float speed_hist_[32] = {};
    int hist_pos_ = 0;
    float crash_ = 0.0f, jolt_ = 0.0f, jolt_dir_ = 1.0f;
    float pull_ = 0.0f, offroad_ = 0.0f;
    uint32_t rng_ = 12345;
    float test_t_ = 0.0f, test_rumble_t_ = 0.0f;
    float refresh_t_ = 0.0f;      // restart effects now and then (DirectInput caps 'infinite' at ~71 min)

    // learning
    int* learn_btn_ = nullptr;
    int* learn_axis_ = nullptr;
    bool* learn_rest_ = nullptr;
    int learn_base_[16] = {};
    uint32_t learn_t0_ = 0;
};

} // namespace vp
