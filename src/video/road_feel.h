// Pseudo Scaler 86 - road "feel" for force feedback.
//
// From the road as drawn (left / right edge of each line) and each line's
// inverse depth, works out how the road bends ahead and where the car is
// across it. In these games a line's road centre sits at
//     x = A + B * inv + C / inv
// relative to the car: B is the car's offset from the road centre (it
// scales with nearness), C the bend (a curve displaces far lines more), A
// any constant camera offset. A least-squares fit over all road lines gives
// B and C without needing to know how the game stores its track.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

#include "game.h"

namespace vp {

class RoadFeel {
public:
    void begin() { lines_.clear(); }
    void set_car_x(float x) { car_x_ = x; }

    // one road line: inverse depth and the road's span in native pixels
    void add_line(float inv, float left, float right)
    {
        if (!(inv > 0.03f) || right <= left) return;
        lines_.push_back({inv, left, right});
    }

    void finish(Feedback& fb, float screen_w) const
    {
        fb.road = false;
        // Road half-width grows with nearness (hw = k * inv). Lines cut by
        // the screen edge only show one edge: take k from whole lines and
        // put the centre half a road width in from the visible edge.
        const float lo = 0.5f, hi = screen_w - 1.5f;
        std::vector<float> ks;
        for (const auto& l : lines_)
            if (l.left > lo && l.right < hi) ks.push_back(0.5f * (l.right - l.left) / l.inv);
        if (ks.size() < 3) return;
        std::nth_element(ks.begin(), ks.begin() + long(ks.size() / 2), ks.end());
        const float k = ks[ks.size() / 2];

        double n = 0, su = 0, sv = 0, suu = 0, suv = 0, svv = 0, sx = 0, sux = 0, svx = 0;
        float umin = 1e9f, umax = -1e9f;
        bool car_ok = false;
        float best = 1e9f, car_c = 0, car_hw = 0;
        for (const auto& l : lines_) {
            const bool cl = l.left <= lo, cr = l.right >= hi;
            if (cl && cr) continue;
            const float hw = k * l.inv;
            const float centre = cl ? l.right - hw : cr ? l.left + hw : 0.5f * (l.left + l.right);
            const float c = centre - car_x_;
            const double u = l.inv, v = 1.0 / l.inv;
            n += 1; su += u; sv += v; suu += u * u; suv += u * v; svv += v * v; sx += c; sux += u * c; svx += v * c;
            umin = std::min(umin, l.inv); umax = std::max(umax, l.inv);
            const float d = std::fabs(l.inv - 1.0f);
            if (d < best) { best = d; car_ok = d < 0.35f; car_c = c; car_hw = hw; }
        }
        if (n >= 3 && car_ok && car_hw > 4.0f) fb.lateral = std::clamp(-car_c / car_hw, -3.0f, 3.0f);
        else if (n >= 3) {
            // car line not drawn (below the screen): extrapolate the fit later
        }
        if (n < 8 || umax - umin < 0.3f) { fb.road = n >= 3 && car_ok; return; }
        auto det3 = [](double m11, double m12, double m13, double m21, double m22, double m23, double m31, double m32, double m33) {
            return m11 * (m22 * m33 - m23 * m32) - m12 * (m21 * m33 - m23 * m31) + m13 * (m21 * m32 - m22 * m31);
        };
        const double D = det3(n, su, sv, su, suu, suv, sv, suv, svv);
        if (std::fabs(D) < 1e-9) return;
        const double A = det3(sx, su, sv, sux, suu, suv, svx, suv, svv) / D;
        const double B = det3(n, sx, sv, su, sux, suv, sv, svx, svv) / D;
        const double C = det3(n, su, sx, su, suu, sux, sv, suv, svx) / D;
        // bend: how far the road centre is displaced at 4x the car's
        // distance, relative to half the screen
        fb.curve = std::clamp(float(C * 4.0 / (screen_w * 0.5)), -1.0f, 1.0f);
        if (!car_ok) fb.lateral = std::clamp(-float(A + B + C) / k, -3.0f, 3.0f); // the fit at inv 1
        fb.road = true;
    }

private:
    struct Line { float inv, left, right; };
    std::vector<Line> lines_;
    float car_x_ = 160.0f;
};

// Longest run of 'road' pixels on a line (forks: the wider branch).
template <class IsRoad>
inline bool longest_run(int w, IsRoad is_road, float& left, float& right)
{
    int best = 0, bl = 0, start = -1;
    for (int x = 0; x <= w; ++x) {
        const bool r = x < w && is_road(x);
        if (r && start < 0) start = x;
        if (!r && start >= 0) {
            if (x - start > best) { best = x - start; bl = start; }
            start = -1;
        }
    }
    if (best < 3) return false;
    left = float(bl);
    right = float(bl + best - 1);
    return true;
}

// Fill fb.road / curve / lateral from per-line road spans and depths.
// span(line, left, right) -> bool; inv(line) -> inverse depth (<= 0: none)
template <class SpanFn, class InvFn>
inline void road_feel(int lines, float car_x, float screen_w, SpanFn span, InvFn inv, Feedback& fb)
{
    RoadFeel f;
    f.set_car_x(car_x);
    f.begin();
    for (int line = 0; line < lines; ++line) {
        const float v = inv(line);
        if (!(v > 0.0f)) continue;
        float l, r;
        if (span(line, l, r)) f.add_line(v, l, r);
    }
    f.finish(fb, screen_w);
}

} // namespace vp
