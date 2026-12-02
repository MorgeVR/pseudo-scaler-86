// Pseudo Scaler 86 - VR controller steering.
//
// Two-hand wheel: the controllers are the two sides of a steering wheel.
// The line from the left hand to the right hand, seen along the direction of
// the screen (the wheel's axis), gives the wheel's angle; it is followed
// through full turns, so locks over 360 degrees work. One-hand tilt: the roll
// of one controller. Thumbstick: the stick's X axis. A missing controller
// falls back from the wheel to tilting the other one.
#pragma once
#include "frontend/config.h"
#include "vr/vr_input.h"

namespace vp::vr {

class Steering {
public:
    // forward: horizontal unit vector from the player towards the screen.
    // Returns -1 (full left) .. +1 (full right).
    float update(const VrConfig& cfg, const ControllerState& cs, Vec3 forward, float dt);

    // Make the current hand position the straight-ahead position.
    void recenter() { recenter_ = true; }

    // degrees the wheel is turned (two-hand / tilt), for display
    float angle_deg() const { return last_deg_; }
    const char* source() const { return source_; }

private:
    float filter(const VrConfig& cfg, float target, float dt);

    bool have_wheel_ = false;   // continuity of the two-hand angle
    float wheel_deg_ = 0.0f;    // unwrapped
    float prev_raw_ = 0.0f;
    float wheel_zero_ = 0.0f, tilt_zero_ = 0.0f;
    bool recenter_ = false;
    float out_ = 0.0f;
    float last_deg_ = 0.0f;
    const char* source_ = "";
};

// Pure helpers (tested in tests/test_vr_steering.cpp)
// Angle of the wheel in degrees, + = turned right (clockwise as the driver sees it).
float wheel_angle_deg(Vec3 left, Vec3 right, Vec3 forward);
// Roll of a controller in degrees, + = rolled right.
float tilt_angle_deg(Quat grip);
// Map an angle to -1..1 for a given lock-to-lock range, with a dead zone in %.
float angle_to_steer(float deg, float lock_to_lock, int deadzone_pct);

} // namespace vp::vr
