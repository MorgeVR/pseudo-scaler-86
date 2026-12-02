// Pseudo Scaler 86 - Taito TC0150ROD road generator.
//
// Two roads (A and B, for forks), 256 lines each in two banks, drawn from a
// 2bpp road graphics ROM. Behaviour follows MAME's tc0150rod_draw, including
// its edge/body priority rules.
#pragma once
#include <cstdint>
#include <vector>

#include "machines/taitoz/chips.h"
#include "video/canvas.h"

namespace vp::taitoz {

struct RoadParams {
    int y_offs = -1;          // road line = bitmap row + y_offs
    int palette_offs = 0xc0;  // in units of 16 pens
    int type = 0;             // 0 = Chase H.Q. style colouring
    bool road_trans = false;
    uint8_t low_priority = 1, high_priority = 2;
};

class TC0150ROD {
public:
    Mem16 ram{0x2000};

    void reset() { ram.clear(); }
    void set_gfx(const std::vector<uint8_t>* rom) { rom_ = rom; }

    // Build the 320-pixel line for a bitmap row. Pixels have bit 15 set when
    // transparent; bits 0-11 are the pen. Returns false if nothing to draw.
    bool build_line(int y, const RoadParams& p, uint16_t* line, int screen_width) const;

    // Road graphics rows for a line (-1 = no road). The row encodes distance:
    // road ROMs hold each row pre-scaled for its distance from the camera.
    void line_gfx(int y, const RoadParams& p, int& gfx_a, int& gfx_b) const;

    // Screen span (native pixels) of the road body plus edges for a bitmap
    // row: road A, or road B where only B is drawn. False: no road.
    bool line_span(int y, const RoadParams& p, int screen_width, float& left, float& right) const;

    // Road widths in pixels for stereo depth (0 = no road on this line).
    void line_widths(int y, const RoadParams& p, float& width_a, float& width_b) const;

    // Draw rows of the canvas. shift_for_row gives the horizontal shift in
    // output pixels for each native bitmap row.
    template <class ShiftFn>
    void draw(Canvas& c, const RoadParams& p, ShiftFn shift_for_row) const;

    uint16_t control() const { return ram.w(0xfff); }

private:
    uint16_t gfx_word(uint32_t index) const
    {
        const size_t b = size_t(index) * 2;
        if (!rom_ || b + 1 >= rom_->size()) return 0;
        return uint16_t((*rom_)[b] | ((*rom_)[b + 1] << 8)); // little-endian words, as MAME reads them
    }
    const std::vector<uint8_t>* rom_ = nullptr;
};

template <class ShiftFn>
void TC0150ROD::draw(Canvas& c, const RoadParams& p, ShiftFn shift_for_row) const
{
    uint16_t line[512];
    const int sw = c.native_w;
    const int priority_switch_line = (control() & 0x00ff) - p.y_offs;
    int built_row = -1;
    bool have = false;
    for (int Y = 0; Y < c.h; ++Y) {
        const int y = c.native_row(Y);
        if (y != built_row) {
            have = build_line(y, p, line, sw);
            built_row = y;
        }
        if (!have) continue;
        const uint8_t pri = (y > priority_switch_line) ? p.high_priority : p.low_priority;
        const int shift = shift_for_row(y);
        uint16_t* dp = c.pen.data() + size_t(Y) * c.w;
        uint8_t*  pp = c.pri.data() + size_t(Y) * c.w;
        for (int X = 0; X < c.w; ++X) {
            int nx = floor_div(X - shift, c.scale);
            // extend the edge pixels when parallax moves the line sideways
            if (nx < 0) nx = 0;
            else if (nx >= sw) nx = sw - 1;
            const uint16_t v = line[nx];
            if (v < 0x7fff) {
                dp[X] = v;
                pp[X] = pri;
            }
        }
    }
}

} // namespace vp::taitoz
