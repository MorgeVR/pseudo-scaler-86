// Pseudo Scaler 86 - indexed drawing surface with a priority map.
//
// Layers are drawn at 'scale' times the native resolution. 'y0' is the first
// native bitmap row that is visible (arcade bitmaps often start the visible
// area a few lines down).
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace vp {

struct Canvas {
    int scale = 1;
    int native_w = 0, native_h = 0, y0 = 0;
    int w = 0, h = 0;
    std::vector<uint16_t> pen;
    std::vector<uint8_t>  pri;

    void setup(int nw, int nh, int first_row, int s)
    {
        scale = s < 1 ? 1 : s;
        native_w = nw; native_h = nh; y0 = first_row;
        w = nw * scale; h = nh * scale;
        pen.assign(size_t(w) * h, 0);
        pri.assign(size_t(w) * h, 0);
    }
    void clear(uint16_t p = 0)
    {
        std::fill(pen.begin(), pen.end(), p);
        std::fill(pri.begin(), pri.end(), 0);
    }
    // native bitmap row shown on output row Y
    int native_row(int Y) const { return y0 + Y / scale; }
};

// floor(a / b) for b > 0
inline int floor_div(int a, int b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }

} // namespace vp
