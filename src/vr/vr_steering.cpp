#include "vr/vr_steering.h"

#include <algorithm>
#include <cmath>

namespace vp::vr {

static constexpr float RAD2DEG = 57.29577951f;

float wheel_angle_deg(Vec3 left, Vec3 right, Vec3 forward)
{
    const Vec3 up{0.0f, 1.0f, 0.0f};
    const Vec3 f = normalize(Vec3{forward.x, 0.0f, forward.z});
    const Vec3 side = cross(f, up);              // to the player's right
    const Vec3 d = right - left;
    // seen along the wheel's axis: right hand lower = turned right
    return -std::atan2(dot(d, up), dot(d, side)) * RAD2DEG;
}

float tilt_angle_deg(Quat grip)
{
    const Vec3 x = rotate(grip, Vec3{1.0f, 0.0f, 0.0f});   // the controller's right side
    return -std::atan2(x.y, std::sqrt(x.x * x.x + x.z * x.z)) * RAD2DEG;
}

float angle_to_steer(float deg, float lock_to_lock, int deadzone_pct)
{
    const float half = std::max(1.0f, lock_to_lock * 0.5f);
    float v = std::clamp(deg / half, -1.0f, 1.0f);
    const float dz = float(std::clamp(deadzone_pct, 0, 50)) / 100.0f;
    if (std::fabs(v) <= dz) return 0.0f;
    return std::copysign((std::fabs(v) - dz) / (1.0f - dz), v);
}

float Steering::filter(const VrConfig& cfg, float target, float dt)
{
    // time constant 0 .. 100 ms
    const float tau = float(std::clamp(cfg.smoothing, 0, 100)) * 0.001f;
    if (tau <= 0.0f || dt <= 0.0f) out_ = target;
    else out_ += (target - out_) * std::min(1.0f, dt / tau);
    return out_;
}

float Steering::update(const VrConfig& cfg, const ControllerState& cs, Vec3 forward, float dt)
{
    const Hand& L = cs.hand[0];
    const Hand& R = cs.hand[1];
    const Hand& one = cfg.left_hand ? L : R;
    const Hand& other = cfg.left_hand ? R : L;

    int mode = cfg.steering;
    if (mode == 0 && !(L.active && R.active)) mode = 1;          // one controller missing: tilt
    const Hand& tilt_hand = (mode == 1 && !one.active) ? other : one;

    float target = 0.0f;
    if (mode == 0) {
        const float raw = wheel_angle_deg(L.grip.position, R.grip.position, forward);
        if (!have_wheel_) wheel_deg_ = raw;
        else wheel_deg_ += std::remainder(raw - prev_raw_, 360.0f);   // the shortest way round
        prev_raw_ = raw;
        have_wheel_ = true;
        if (recenter_) { wheel_zero_ = wheel_deg_; recenter_ = false; }
        last_deg_ = wheel_deg_ - wheel_zero_;
        target = angle_to_steer(last_deg_, float(cfg.lock), cfg.deadzone);
        source_ = "wheel";
    } else if (mode == 1) {
        have_wheel_ = false;
        if (tilt_hand.active) {
            const float a = tilt_angle_deg(tilt_hand.grip.orientation);
            if (recenter_) { tilt_zero_ = a; recenter_ = false; }
            last_deg_ = a - tilt_zero_;
            target = angle_to_steer(last_deg_, float(cfg.tilt), cfg.deadzone);
        }
        source_ = "tilt";
    } else {
        have_wheel_ = false;
        recenter_ = false;
        const Hand& h = one.active ? one : other;
        const float dz = std::max(0.08f, float(cfg.deadzone) / 100.0f);
        const float x = h.stick_x;
        target = std::fabs(x) <= dz ? 0.0f : std::copysign((std::fabs(x) - dz) / (1.0f - dz), x);
        last_deg_ = 0.0f;
        source_ = "stick";
        out_ = target;                            // the stick needs no smoothing
        return out_;
    }
    return filter(cfg, target, dt);
}

} // namespace vp::vr
