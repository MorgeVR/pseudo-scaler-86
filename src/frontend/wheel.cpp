#include <string>
#include <cstdint>
#include <cstdlib>
#include "frontend/wheel.h"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "core/log.h"

namespace vp {

namespace {

std::string lower(std::string s)
{
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Joysticks that are steering wheels even when SDL does not say so
bool wheel_like_name(const std::string& n)
{
    static const char* keys[] = {"wheel", "racing", "driving", "g25", "g27", "g29", "g920", "g923", "g pro", "fanatec", "thrustmaster",
                                 "t150", "t248", "t300", "t500", "tmx", "moza", "simucube", "simagic", "cammus", "csl", "dfgt"};
    const std::string l = lower(n);
    for (const char* k : keys) if (l.find(k) != std::string::npos) return true;
    return false;
}

} // namespace

void Wheel::open()
{
    if (js_ || !cfg_.enabled) return;
    if (!SDL_WasInit(SDL_INIT_JOYSTICK)) SDL_InitSubSystem(SDL_INIT_JOYSTICK);
    if (!SDL_WasInit(SDL_INIT_HAPTIC)) SDL_InitSubSystem(SDL_INIT_HAPTIC);
    int pick = -1, score = 0;
    const std::string want = lower(cfg_.device);
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        const char* n = SDL_JoystickNameForIndex(i);
        const std::string name = n ? n : "";
        VP_INFO("joystick %d: %s (type %d%s)", i, name.c_str(), int(SDL_JoystickGetDeviceType(i)), SDL_IsGameController(i) ? ", gamepad" : "");
        int s = 0;
        if (!want.empty() && lower(name).find(want) != std::string::npos) s = 3;
        else if (SDL_JoystickGetDeviceType(i) == SDL_JOYSTICK_TYPE_WHEEL) s = 2;
        else if (!SDL_IsGameController(i) && wheel_like_name(name)) s = 1;
        if (s > score) { score = s; pick = i; }
    }
    if (pick < 0) return;
    js_ = SDL_JoystickOpen(pick);
    if (!js_) return;
    id_ = SDL_JoystickInstanceID(js_);
    const char* n = SDL_JoystickName(js_);
    name_ = n ? n : "wheel";
    VP_INFO("wheel: %s (%d axes, %d buttons, %d hats)", name_.c_str(), SDL_JoystickNumAxes(js_), SDL_JoystickNumButtons(js_),
            SDL_JoystickNumHats(js_));
    open_haptic();
}

// Force feedback. SDL only ties a joystick to its haptic device when both
// come from the same driver (on Windows: DirectInput). A wheel read through
// another driver (raw input, Windows.Gaming.Input, HIDAPI) reports no force
// feedback even though DirectInput can drive it, so fall back to finding the
// haptic device by name.
void Wheel::open_haptic()
{
    const int nh = SDL_NumHaptics();
    for (int i = 0; i < nh; ++i) {
        const char* hn = SDL_HapticName(i);
        VP_INFO("haptic device %d: %s", i, hn ? hn : "?");
    }
    if (SDL_JoystickIsHaptic(js_) == 1) {
        haptic_ = SDL_HapticOpenFromJoystick(js_);
        if (!haptic_) VP_WARN("wheel: SDL_HapticOpenFromJoystick failed: %s", SDL_GetError());
    } else {
        VP_INFO("wheel: SDL does not link this joystick to a force feedback device; searching by name");
    }
    if (!haptic_) {
        const std::string wn = lower(name_);
        int pick = -1, best = 0;
        for (int i = 0; i < nh; ++i) {
            const char* c = SDL_HapticName(i);
            const std::string hn = lower(c ? c : "");
            int sc = 0;
            if (!hn.empty() && (hn == wn || hn.find(wn) != std::string::npos || wn.find(hn) != std::string::npos)) sc = 3;
            else if (wheel_like_name(hn)) sc = 2;
            else if (nh == 1) sc = 1; // the only force feedback device there is
            if (sc > best) { best = sc; pick = i; }
        }
        if (pick >= 0) {
            haptic_ = SDL_HapticOpen(pick);
            if (haptic_) VP_INFO("wheel: using force feedback device %d (%s)", pick, SDL_HapticName(pick));
            else VP_WARN("wheel: SDL_HapticOpen(%d) failed: %s", pick, SDL_GetError());
        }
    }
    if (!haptic_) {
        ffb_status_ = nh ? "no force feedback device matched the wheel" : "no force feedback device found (wheel driver / G HUB installed?)";
        VP_WARN("wheel: no force feedback: %s", ffb_status_.c_str());
        return;
    }
    caps_ = SDL_HapticQuery(haptic_);
    if (caps_ & SDL_HAPTIC_AUTOCENTER) SDL_HapticSetAutocenter(haptic_, 0); // our spring replaces it
    if (caps_ & SDL_HAPTIC_GAIN) SDL_HapticSetGain(haptic_, 100);
    ffb_status_ = ffb_caps();
    VP_INFO("wheel force feedback: %s (%d axes, %d effects)", ffb_status_.c_str(), SDL_HapticNumAxes(haptic_), SDL_HapticNumEffects(haptic_));
}

void Wheel::close()
{
    if (haptic_) {
        SDL_HapticStopAll(haptic_);
        SDL_HapticClose(haptic_);
        haptic_ = nullptr;
    }
    if (js_) SDL_JoystickClose(js_);
    js_ = nullptr;
    id_ = -1;
    caps_ = 0;
    ffb_status_ = "no wheel";
    dir_type_ = -1;
    fail_count_ = 0;
    ffb_error_ = false;
    spring_id_ = damper_id_ = const_id_ = sine_id_ = -1;
    spring_on_ = damper_on_ = const_on_ = sine_on_ = false;
    last_spring_ = last_damper_ = last_sine_ = last_period_ = -1;
    last_const_ = 1 << 20;
}

std::string Wheel::ffb_caps() const
{
    if (!haptic_) return "none";
    std::string s;
    auto add = [&](unsigned bit, const char* n) { if (caps_ & bit) { if (!s.empty()) s += ", "; s += n; } };
    add(SDL_HAPTIC_CONSTANT, "constant");
    add(SDL_HAPTIC_SPRING, "spring");
    add(SDL_HAPTIC_DAMPER, "damper");
    add(SDL_HAPTIC_SINE, "sine");
    add(SDL_HAPTIC_GAIN, "gain");
    add(SDL_HAPTIC_AUTOCENTER, "autocenter");
    return s.empty() ? "no usable effects" : s;
}

int Wheel::num_axes() const { return js_ ? SDL_JoystickNumAxes(js_) : 0; }
int Wheel::num_buttons() const { return js_ ? SDL_JoystickNumButtons(js_) : 0; }
int Wheel::axis(int a) const { return (js_ && a >= 0 && a < num_axes()) ? SDL_JoystickGetAxis(js_, a) : 0; }

void Wheel::learn_axis(int* target, bool* rest_high)
{
    learn_axis_ = target;
    learn_rest_ = rest_high;
    learn_btn_ = nullptr;
    learn_t0_ = SDL_GetTicks();
    for (int a = 0; a < 16; ++a) learn_base_[a] = axis(a);
}

void Wheel::poll_learning()
{
    if (!learning()) return;
    if (!js_ || SDL_GetTicks() - learn_t0_ > 10000) { cancel_learning(); return; }
    if (!learn_axis_) return;
    int best = -1, best_d = 20000;
    for (int a = 0; a < std::min(16, num_axes()); ++a) {
        const int d = std::abs(axis(a) - learn_base_[a]);
        if (d > best_d) { best_d = d; best = a; }
    }
    if (best < 0) return;
    *learn_axis_ = best;
    if (learn_rest_) *learn_rest_ = learn_base_[best] > 0; // the pedal's resting end
    VP_INFO("wheel: axis %d assigned", best);
    cancel_learning();
}

Wheel::Action Wheel::on_event(const SDL_Event& ev, bool menu_open)
{
    if (!js_) return Action::None;
    if (ev.type == SDL_JOYBUTTONDOWN && ev.jbutton.which == id_) {
        const int b = ev.jbutton.button;
        if (learn_btn_) {
            *learn_btn_ = b;
            VP_INFO("wheel: button %d assigned", b);
            cancel_learning();
            return Action::None;
        }
        if (b == cfg_.btn_menu) return Action::Menu;
        if (menu_open) {
            const bool none = cfg_.btn_start < 0 && cfg_.btn_fire < 0 && cfg_.btn_turbo < 0;
            if (none || b == cfg_.btn_start || b == cfg_.btn_fire || b == cfg_.btn_turbo) return Action::MenuSelect;
            return Action::None;
        }
        if (b == cfg_.btn_gear_toggle) return Action::GearToggle;
        if (b == cfg_.btn_gear_low) return Action::GearLow;
        if (b == cfg_.btn_gear_high) return Action::GearHigh;
    }
    if (ev.type == SDL_JOYHATMOTION && ev.jhat.which == id_ && menu_open) {
        switch (ev.jhat.value) {
            case SDL_HAT_UP: return Action::MenuUp;
            case SDL_HAT_DOWN: return Action::MenuDown;
            case SDL_HAT_LEFT: return Action::MenuLeft;
            case SDL_HAT_RIGHT: return Action::MenuRight;
            default: break;
        }
    }
    return Action::None;
}

float Wheel::pedal(int a, bool rest_high) const
{
    if (a < 0 || a >= num_axes()) return 0.0f;
    const float v = float(axis(a));
    const float p = rest_high ? (32767.0f - v) / 65535.0f : (v + 32768.0f) / 65535.0f;
    return std::clamp((p - 0.03f) / 0.94f, 0.0f, 1.0f); // small dead zone at both ends
}

void Wheel::read(Inputs& in)
{
    if (!js_) return;
    // steering: degrees of wheel turn against the game's full lock
    const float angle = float(axis(cfg_.steer_axis)) / 32768.0f * float(cfg_.rotation) * 0.5f;
    float s = angle / (float(cfg_.lock) * 0.5f);
    const float dz = float(cfg_.deadzone) / 100.0f;
    if (dz > 0.0f) s = std::fabs(s) <= dz ? 0.0f : std::copysign((std::fabs(s) - dz) / (1.0f - dz), s);
    if (cfg_.linearity > 0) s = std::copysign(std::pow(std::min(std::fabs(s), 1.0f), 1.0f + float(cfg_.linearity) / 50.0f), s);
    s *= float(cfg_.sensitivity) / 100.0f;
    steer_ = std::clamp(s, -1.0f, 1.0f);
    if (std::fabs(steer_) >= std::fabs(in.steer)) in.steer = steer_; // keyboard / pad still work alongside
    float acc, brk;
    if (cfg_.combined_pedals) {
        const float v = float(axis(cfg_.throttle_axis)) / 32768.0f;
        acc = std::clamp(-v, 0.0f, 1.0f);
        brk = std::clamp(v, 0.0f, 1.0f);
    } else {
        acc = pedal(cfg_.throttle_axis, cfg_.throttle_rest_high);
        brk = pedal(cfg_.brake_axis, cfg_.brake_rest_high);
    }
    if (cfg_.pedal_curve > 0) {
        const float g = 1.0f + float(cfg_.pedal_curve) / 50.0f;
        acc = std::pow(acc, g);
        brk = std::pow(brk, g);
    }
    in.accel = std::max(in.accel, acc);
    in.brake = std::max(in.brake, brk);
    auto held = [&](int b) { return b >= 0 && b < num_buttons() && SDL_JoystickGetButton(js_, b); };
    in.turbo = in.turbo || held(cfg_.btn_turbo);
    in.fire = in.fire || held(cfg_.btn_fire);
    in.fire2 = in.fire2 || held(cfg_.btn_fire2);
    in.coin1 = in.coin1 || held(cfg_.btn_coin);
    in.start1 = in.start1 || held(cfg_.btn_start);
}

// Direction encodings, tried in order until the driver accepts one:
// the steering axis (SDL 2.26+, made for wheels), x axis cartesian, polar.
void Wheel::set_direction(SDL_HapticDirection& d, int t) const
{
    d = SDL_HapticDirection{};
    switch (t) {
        case 0: d.type = SDL_HAPTIC_STEERING_AXIS; break;
        case 1: d.type = SDL_HAPTIC_CARTESIAN; d.dir[0] = 1; break;
        default: d.type = SDL_HAPTIC_POLAR; d.dir[0] = 9000; break; // force from the east
    }
}

void Wheel::set_effect(int& id, SDL_HapticEffect& e, bool& running, const char* what)
{
    if (id == -2) return; // the wheel refused this effect
    SDL_HapticDirection* dir = e.type == SDL_HAPTIC_CONSTANT ? &e.constant.direction
                             : e.type == SDL_HAPTIC_SINE     ? &e.periodic.direction
                                                             : &e.condition.direction;
    if (id >= 0) {
        set_direction(*dir, dir_type_ < 0 ? 0 : dir_type_);
        if (SDL_HapticUpdateEffect(haptic_, id, &e) < 0) {
            if (fail_count_++ < 20) VP_WARN("wheel: %s update failed: %s", what, SDL_GetError());
            SDL_HapticDestroyEffect(haptic_, id); // start over below
            id = -1;
            running = false;
        }
    }
    if (id < 0) {
        std::string errs;
        const int first = dir_type_ < 0 ? 0 : dir_type_;
        for (int t = first; t < 3 && id < 0; ++t) {
            set_direction(*dir, t);
            id = SDL_HapticNewEffect(haptic_, &e);
            if (id >= 0) {
                if (dir_type_ < 0) VP_INFO("wheel: effects accepted with direction mode %d", t);
                dir_type_ = t;
            } else {
                errs += std::string(errs.empty() ? "" : " / ") + SDL_GetError();
                if (dir_type_ >= 0) break;
            }
        }
        if (id < 0) {
            VP_WARN("wheel: %s effect not created: %s", what, errs.c_str());
            ffb_status_ = std::string(what) + " refused: " + errs;
            ffb_error_ = true;
            id = -2;
            return;
        }
    }
    if (!running) {
        if (SDL_HapticRunEffect(haptic_, id, 1) < 0) {
            if (fail_count_++ < 20) VP_WARN("wheel: %s did not start: %s", what, SDL_GetError());
            ffb_status_ = std::string(what) + " did not start: " + SDL_GetError();
            ffb_error_ = true;
        } else {
            running = true;
        }
    }
}

void Wheel::update_ffb(const Feedback& fb, bool paused, bool active, SDL_GameController* pad, float dt)
{
    const bool on = cfg_.ffb;
    const float gain = on ? float(cfg_.strength) / 100.0f : 0.0f;

    // ---- signals from the game
    const bool known = fb.speed_kmh >= 0.0f && fb.speed_kmh < fb.top_kmh * 1.6f;
    const float speed = known ? std::clamp(fb.speed_kmh / fb.top_kmh, 0.0f, 1.0f) : 0.0f;
    // crash: a big drop in speed within half a second
    speed_hist_[hist_pos_] = speed;
    hist_pos_ = (hist_pos_ + 1) % 32;
    float recent = 0.0f;
    for (float v : speed_hist_) recent = std::max(recent, v);
    if (known && active && !paused && recent - speed > 0.22f && crash_ < 0.3f) {
        crash_ = 1.0f;
        jolt_ = 1.0f;
        rng_ = rng_ * 1103515245u + 12345u;
        jolt_dir_ = (rng_ >> 16) & 1 ? 1.0f : -1.0f;
        for (float& v : speed_hist_) v = speed; // one pulse per crash
    }
    crash_ = std::max(0.0f, crash_ - dt / 0.6f);
    jolt_ = std::max(0.0f, jolt_ - dt / 0.15f);
    // bend and off-road, smoothed against single-frame glitches
    const float pull_target = (fb.road && active && !paused) ? std::clamp(-fb.curve * 3.0f, -1.0f, 1.0f) * speed : 0.0f;
    pull_ += (pull_target - pull_) * std::min(1.0f, dt * 6.0f);
    const float off_target = (fb.road && active && !paused && std::fabs(fb.lateral) > 1.05f) ? std::min(1.0f, 0.5f + (std::fabs(fb.lateral) - 1.0f)) : 0.0f;
    offroad_ += (off_target - offroad_) * std::min(1.0f, dt * 10.0f);
    const float moving = std::min(1.0f, speed * 4.0f);

    float rumble = paused ? 0.0f : float(cfg_.rumble) / 100.0f * std::max({offroad_ * moving, crash_, fb.rumble});
    if (test_rumble_t_ > 0.0f) { rumble = std::max(rumble, 0.8f); test_rumble_t_ -= dt; }
    const float engine = (paused || !active || !known) ? 0.0f : float(cfg_.engine) / 100.0f * (0.15f + 0.35f * speed);

    float test_pull = 0.0f;
    if (test_t_ > 0.0f) {
        test_pull = test_t_ > 1.0f ? -0.6f : 0.6f; // + pushes the wheel right
        test_t_ -= dt;
    }

    // ---- gamepad: rumble motors only
    if (pad && !js_) {
        const float lo = std::clamp(gain * std::max({rumble, jolt_ * 0.8f, std::fabs(test_pull)}), 0.0f, 1.0f);
        const float hi = std::clamp(gain * engine, 0.0f, 1.0f);
        SDL_GameControllerRumble(pad, uint16_t(lo * 65535.0f), uint16_t(hi * 65535.0f), 100);
        return;
    }
    if (!haptic_) return;
    if ((refresh_t_ += dt) > 1800.0f) {
        refresh_t_ = 0.0f;
        spring_on_ = damper_on_ = const_on_ = sine_on_ = false; // re-run on the next update
        last_spring_ = last_damper_ = last_sine_ = last_period_ = -1;
        last_const_ = 1 << 20;
    }

    // ---- wheel forces
    const float k = float(cfg_.centering) / 100.0f * (known && active ? 0.3f + 0.7f * speed : 0.5f) * gain;
    const float d = float(cfg_.damper) / 100.0f * gain;
    const float dir = cfg_.invert ? -1.0f : 1.0f;
    float level = (float(cfg_.road) / 100.0f * pull_ + jolt_ * jolt_dir_ * 0.6f * float(cfg_.rumble) / 100.0f + test_pull) * gain;

    if (!(caps_ & SDL_HAPTIC_SPRING) || spring_id_ == -2) level += -k * std::clamp(steer_ * 1.5f, -1.0f, 1.0f);       // software spring
    if (!(caps_ & SDL_HAPTIC_DAMPER) || damper_id_ == -2) level += -d * std::clamp((steer_ - last_steer_) / std::max(dt, 1e-3f) * 0.15f, -1.0f, 1.0f);
    last_steer_ = steer_;
    // vibration as an alternating force when the wheel has no periodic effect
    const float vib = std::max(rumble, engine) * gain;
    if ((!(caps_ & SDL_HAPTIC_SINE) || sine_id_ == -2) && vib > 0.0f) {
        static int flip = 0;
        flip ^= 1;
        level += (flip ? 1.0f : -1.0f) * vib * 0.5f;
    }
    level = std::clamp(level * dir, -1.0f, 1.0f);
    if (std::fabs(level) > 0.005f && cfg_.min_force > 0) {
        const float m = float(cfg_.min_force) / 100.0f;
        level = std::copysign(m + (1.0f - m) * std::fabs(level), level);
    }

    if (caps_ & SDL_HAPTIC_SPRING) {
        const int v = int(k * 32767.0f);
        if (v != last_spring_) {
            SDL_HapticEffect e{};
            e.type = SDL_HAPTIC_SPRING;
            e.condition.direction.type = SDL_HAPTIC_CARTESIAN;
            e.condition.direction.dir[0] = 1;
            e.condition.length = SDL_HAPTIC_INFINITY;
            e.condition.right_sat[0] = e.condition.left_sat[0] = 0xffff;
            e.condition.right_coeff[0] = e.condition.left_coeff[0] = int16_t(v);
            set_effect(spring_id_, e, spring_on_, "spring");
            last_spring_ = v;
        }
    }
    if (caps_ & SDL_HAPTIC_DAMPER) {
        const int v = int(d * 32767.0f);
        if (v != last_damper_) {
            SDL_HapticEffect e{};
            e.type = SDL_HAPTIC_DAMPER;
            e.condition.direction.type = SDL_HAPTIC_CARTESIAN;
            e.condition.direction.dir[0] = 1;
            e.condition.length = SDL_HAPTIC_INFINITY;
            e.condition.right_sat[0] = e.condition.left_sat[0] = 0xffff;
            e.condition.right_coeff[0] = e.condition.left_coeff[0] = int16_t(v);
            set_effect(damper_id_, e, damper_on_, "damper");
            last_damper_ = v;
        }
    }
    if (caps_ & SDL_HAPTIC_CONSTANT) {
        const int v = int(level * 32767.0f);
        if (std::abs(v - last_const_) > 160) { // ~0.5 %: keep the USB traffic down
            SDL_HapticEffect e{};
            e.type = SDL_HAPTIC_CONSTANT;
            e.constant.direction.type = SDL_HAPTIC_CARTESIAN;
            e.constant.direction.dir[0] = 1;
            e.constant.length = SDL_HAPTIC_INFINITY;
            e.constant.level = int16_t(v);
            set_effect(const_id_, e, const_on_, "constant force");
            last_const_ = v;
        }
    }
    if (caps_ & SDL_HAPTIC_SINE) {
        const int v = int(vib * 32767.0f * 0.5f);
        const int period = rumble >= engine ? 45 : 22; // bumpy rumble / finer engine buzz (ms)
        if (std::abs(v - last_sine_) > 160 || period != last_period_) {
            SDL_HapticEffect e{};
            e.type = SDL_HAPTIC_SINE;
            e.periodic.direction.type = SDL_HAPTIC_CARTESIAN;
            e.periodic.direction.dir[0] = 1;
            e.periodic.length = SDL_HAPTIC_INFINITY;
            e.periodic.period = uint16_t(period);
            e.periodic.magnitude = int16_t(v);
            set_effect(sine_id_, e, sine_on_, "sine");
            last_sine_ = v;
            last_period_ = period;
        }
    }
}

void Wheel::stop_ffb(SDL_GameController* pad)
{
    if (pad) SDL_GameControllerRumble(pad, 0, 0, 0);
    if (haptic_) {
        SDL_HapticStopAll(haptic_);
        spring_on_ = damper_on_ = const_on_ = sine_on_ = false;
        last_spring_ = last_damper_ = last_sine_ = last_period_ = -1;
        last_const_ = 1 << 20;
    }
}

} // namespace vp
