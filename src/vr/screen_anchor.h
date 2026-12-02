// Pseudo Scaler 86 - VR: where the virtual screen stands.
// Recentring remembers the head's position and the direction it faces
// (yaw only); the screen then stands 'distance' ahead of that point, so the
// menu's size / distance / height changes apply straight away.
#pragma once
#include <cmath>

#include "vr/vr_app.h"
#include "vr/vr_input.h"

namespace vp::vr {

struct ScreenAnchor {
    bool valid = false;
    Vec3 eye;                    // head position when recentred
    Vec3 forward{0, 0, -1};      // horizontal, towards the screen
    float yaw = 0.0f;

    void recenter(const Pose& head)
    {
        Vec3 f = rotate(head.orientation, Vec3{0, 0, -1});
        f.y = 0.0f;
        forward = length(f) < 1e-3f ? Vec3{0, 0, -1} : normalize(f);
        yaw = std::atan2(-forward.x, -forward.z);
        eye = head.position;
        valid = true;
    }
    Pose pose(const ScreenGeometry& g) const
    {
        Pose p;
        p.orientation = quat_yaw(yaw);
        p.position = eye + forward * g.distance + Vec3{0.0f, g.height, 0.0f};
        return p;
    }
};

} // namespace vp::vr
