#include <cstdint>
#include "machines/taitoz/tc0100scn.h"

#include <algorithm>
#include <vector>

namespace vp::taitoz {

// Standard-width RAM layout (word offsets)
static constexpr uint32_t BG0_RAM = 0x0000, TX_RAM = 0x2000, CHAR_RAM = 0x3000,
                          BG1_RAM = 0x4000, BG0_ROWSCROLL = 0x6000, BG1_ROWSCROLL = 0x6200,
                          COLSCROLL = 0x7000;

bool TC0100SCN::draw(int layer, Canvas& c, bool opaque, uint8_t pri_or, int shift0, const int* row_shift) const
{
    if (disabled(layer)) return false;
    if (!bg_ && layer != 2) return false;

    // Each native row is decoded once into 'line' (with a margin for the
    // horizontal shift) and then sampled at output resolution.
    const int s = c.scale;
    static thread_local std::vector<uint16_t> line; // pen | 0x8000 = transparent
    int shift = shift0, nx_min = 0, span = 0;

    int cached_row = -1;
    for (int Y = 0; Y < c.h; ++Y) {
        const int y = c.native_row(Y); // MAME bitmap row
        if (y != cached_row) {
            cached_row = y;
            if (row_shift) shift = row_shift[y - c.y0];
            nx_min = floor_div(0 - shift, s);
            span = floor_div(c.w - 1 - shift, s) - nx_min + 1;
            line.resize(size_t(span));
            if (layer == 2) {
                const int ty = (y - 8 - int16_t(ctrl[5])) & 511;
                const int xbase = 16 - int16_t(ctrl[2]);
                for (int i = 0; i < span; ++i) {
                    const int tx = (nx_min + i + xbase) & 511;
                    const uint16_t attr = ram.w(TX_RAM + (ty >> 3) * 64 + (tx >> 3));
                    int px = tx & 7, py = ty & 7;
                    if (attr & 0x4000) px = 7 - px;
                    if (attr & 0x8000) py = 7 - py;
                    const uint16_t row = ram.w(CHAR_RAM + (attr & 0xff) * 8 + py);
                    const int pix = (((row >> (15 - px)) & 1) << 1) | ((row >> (7 - px)) & 1);
                    line[size_t(i)] = uint16_t(((((attr >> 8) & 0x3f) << 4) + pix) | (pix ? 0 : 0x8000));
                }
            } else {
                const uint32_t tm = (layer == 0) ? BG0_RAM : BG1_RAM;
                const uint32_t rs_base = (layer == 0) ? BG0_ROWSCROLL : BG1_ROWSCROLL;
                const int scx = int16_t(ctrl[layer]);
                const int scy = int16_t(ctrl[3 + layer]);
                const int ty0 = (y - 8 - scy) & 511;
                const int rowscroll = int16_t(ram.w(rs_base + ((y - 8) & 0x1ff)));
                const int xbase = 16 - scx - rowscroll;
                for (int i = 0; i < span; ++i) {
                    const int tx = (nx_min + i + xbase) & 511;
                    int ty = ty0;
                    if (layer == 1) ty = (ty0 - int16_t(ram.w(COLSCROLL + ((tx & 0x3ff) >> 3)))) & 511;
                    const uint32_t idx = uint32_t((ty >> 3) * 64 + (tx >> 3));
                    const uint16_t attr = ram.w(tm + idx * 2);
                    const uint16_t code = ram.w(tm + idx * 2 + 1);
                    int px = tx & 7, py = ty & 7;
                    if (attr & 0x4000) px = 7 - px;
                    if (attr & 0x8000) py = 7 - py;
                    const int pix = bg_->tile(code)[py * 8 + px];
                    line[size_t(i)] = uint16_t((((attr & 0xff) << 4) + pix) | (pix ? 0 : 0x8000));
                }
            }
        }
        uint16_t* dp = c.pen.data() + size_t(Y) * c.w;
        uint8_t*  pp = c.pri.data() + size_t(Y) * c.w;
        int X = 0;
        for (int i = 0; i < span; ++i) {
            const int Xend = std::min(c.w, (nx_min + i + 1) * s + shift);
            const uint16_t v = line[size_t(i)];
            if (!(v & 0x8000) || opaque) {
                const uint16_t pen = v & 0x7fff;
                for (; X < Xend; ++X) { dp[X] = pen; pp[X] |= pri_or; }
            } else {
                X = std::max(X, Xend);
            }
        }
    }
    return true;
}

} // namespace vp::taitoz
