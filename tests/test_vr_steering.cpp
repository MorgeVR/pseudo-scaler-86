// VR steering maths: wheel angle, tilt, unwrapping past half a turn.
#include <cmath>
#include <cstdio>
#include <string_view>

#include "vr/vr_steering.h"

using namespace vp::vr;

static int fails = 0;
static void check(bool ok, const char* what, float got)
{
    std::printf("%s %-46s %.2f\n", ok ? "ok  " : "FAIL", what, got);
    if (!ok) ++fails;
}
static bool near(float a, float b, float e = 0.5f) { return std::fabs(a - b) <= e; }

// hands on a wheel of radius r turned by deg (clockwise as seen by the driver), facing -Z
static void hands(float deg, Vec3& l, Vec3& r, float rad = 0.18f)
{
    const float a = deg * 3.14159265f / 180.0f;
    l = {-rad * std::cos(a), 1.0f + rad * std::sin(a), -0.4f};
    r = {rad * std::cos(a), 1.0f - rad * std::sin(a), -0.4f};
}

int main()
{
    const Vec3 fwd{0, 0, -1};
    Vec3 l, r;
    hands(0, l, r); check(near(wheel_angle_deg(l, r, fwd), 0), "level hands = straight", wheel_angle_deg(l, r, fwd));
    hands(45, l, r); check(near(wheel_angle_deg(l, r, fwd), 45), "turned right 45", wheel_angle_deg(l, r, fwd));
    hands(-90, l, r); check(near(wheel_angle_deg(l, r, fwd), -90), "turned left 90", wheel_angle_deg(l, r, fwd));
    // facing +X instead (player turned round): same result
    {
        const float a = 30.0f * 3.14159265f / 180.0f;
        const Vec3 f2{1, 0, 0};
        const Vec3 L{0.0f, 1.0f + 0.18f * std::sin(a), -0.18f * std::cos(a)};
        const Vec3 R{0.0f, 1.0f - 0.18f * std::sin(a), 0.18f * std::cos(a)};
        check(near(wheel_angle_deg(L, R, f2), 30), "facing +X, turned right 30", wheel_angle_deg(L, R, f2));
    }
    check(near(angle_to_steer(135, 270, 0), 1.0f, 0.001f), "135 deg of 270 lock = full right", angle_to_steer(135, 270, 0));
    check(near(angle_to_steer(-67.5f, 270, 0), -0.5f, 0.001f), "-67.5 of 270 = half left", angle_to_steer(-67.5f, 270, 0));
    check(angle_to_steer(1.0f, 270, 2) == 0.0f, "inside the dead zone", angle_to_steer(1.0f, 270, 2));

    // tilt: rolling the controller right about its forward axis
    {
        const float a = 20.0f * 3.14159265f / 180.0f;
        const Quat q{0.0f, 0.0f, -std::sin(a * 0.5f), std::cos(a * 0.5f)};  // -20 deg about +Z = roll right
        check(near(tilt_angle_deg(q), 20), "tilt right 20", tilt_angle_deg(q));
    }

    // unwrapping: turn steadily to 250 deg right with a 540 lock
    {
        vp::VrConfig cfg;
        cfg.lock = 540; cfg.smoothing = 0; cfg.deadzone = 0;
        Steering s;
        ControllerState cs;
        cs.hand[0].active = cs.hand[1].active = true;
        float out = 0.0f;
        for (int d = 0; d <= 250; d += 5) {
            hands(float(d), cs.hand[0].grip.position, cs.hand[1].grip.position);
            out = s.update(cfg, cs, fwd, 1.0f / 72.0f);
        }
        check(near(s.angle_deg(), 250), "unwrapped to 250 deg", s.angle_deg());
        check(near(out, 250.0f / 270.0f, 0.01f), "steer at 250 of 540", out);
        for (int d = 250; d >= -100; d -= 5) {
            hands(float(d), cs.hand[0].grip.position, cs.hand[1].grip.position);
            out = s.update(cfg, cs, fwd, 1.0f / 72.0f);
        }
        check(near(s.angle_deg(), -100), "back through centre to -100", s.angle_deg());
        // recenter at -100: becomes straight ahead
        s.recenter();
        out = s.update(cfg, cs, fwd, 1.0f / 72.0f);
        check(near(out, 0.0f, 0.01f), "recentered", out);
        // one controller lost: falls back to tilt (level = 0)
        cs.hand[0].active = false;
        cs.hand[1].grip.orientation = Quat{};
        out = s.update(cfg, cs, fwd, 1.0f / 72.0f);
        check(std::string_view(s.source()) == "tilt", "fallback to tilt", out);
    }
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
