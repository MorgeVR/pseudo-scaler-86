// Pseudo Scaler 86 - VR: controller state and small vector maths.
//
// Coordinates are OpenXR's: metres, +X right, +Y up, -Z forward.
#pragma once
#include <cmath>
#include <cstdint>

namespace vp::vr {

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
};
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline Vec3 normalize(Vec3 a) { const float l = length(a); return l > 1e-6f ? a * (1.0f / l) : Vec3{}; }

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};
inline Vec3 rotate(Quat q, Vec3 v)
{
    // v + 2w(u x v) + 2(u x (u x v)), u = (x, y, z)
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 t = cross(u, v) * 2.0f;
    return v + t * q.w + cross(u, t);
}
inline Quat quat_yaw(float yaw)   // rotation about +Y
{
    return {0.0f, std::sin(yaw * 0.5f), 0.0f, std::cos(yaw * 0.5f)};
}

struct Pose {
    Quat orientation;
    Vec3 position;
};

struct Hand {
    bool active = false;      // controller connected and tracked
    Pose grip;                // grip pose (where the hand holds it)
    float trigger = 0.0f, squeeze = 0.0f;
    float stick_x = 0.0f, stick_y = 0.0f;  // +x right, +y up (forward)
    bool stick_click = false;
    bool button_lower = false; // A (right) / X (left)
    bool button_upper = false; // B (right) / Y (left)
    bool menu = false;         // left: the menu button
};

struct ControllerState {
    Hand hand[2];            // 0 left, 1 right
    bool head_valid = false;
    Pose head;
    float ipd = 0.063f;      // metres between the eyes
};

} // namespace vp::vr
