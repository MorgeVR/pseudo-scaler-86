#include <cstdint>
#include "machines/taitoz/tc0480scp.h"

#include <algorithm>
#include <vector>

namespace vp::taitoz {

void TC0480SCP::draw(int layer, Canvas& c, bool opaque, uint8_t pri_or, int shift, const int* row_shift) const
{
    const int s = c.scale;
    const uint16_t pri_reg = ctrl[0xf];
    const bool dbl = (pri_reg & 0x80) != 0;
    const uint32_t wmask = dbl ? 0x3ff : 0x1ff;
    const int map_w = dbl ? 64 : 32;

    // per-layer RAM areas (word offsets)
    const uint32_t scroll_base = (dbl ? 0x4000u : 0x2000u) + uint32_t(layer & 3) * 0x200;
    const uint32_t rowzoom_base = (dbl ? 0x5000u : 0x3000u) + uint32_t((layer - 2) & 1) * 0x200;
    const uint32_t colscroll_base = (dbl ? 0x5400u : 0x3400u) + uint32_t((layer - 2) & 1) * 0x200;
    const uint32_t map_base = uint32_t(layer & 3) * (dbl ? 0x1000u : 0x0800u);

    static thread_local std::vector<uint16_t> line;
    line.resize(size_t(c.w));

    int cached_row = -1;
    bool row_empty = false;
    for (int Y = 0; Y < c.h; ++Y) {
        const int y = c.native_row(Y); // MAME bitmap row
        if (y != cached_row) {
            cached_row = y;
            if (row_shift) shift = row_shift[y - c.y0];
            if (layer == 4) {
                // text: 64x64 8x8 characters from RAM (word 0x7000 on)
                const int sy = (y - y_offset - (int(ctrl[0xd]) - text_yoffs)) & 0x1ff;
                const int xb = x_offset + 3 - (int(ctrl[0xc]) - text_xoffs);
                const int nx0 = floor_div(0 - shift, s);
                int X = 0;
                for (int nx = nx0; X < c.w; ++nx) {
                    const int sx = (nx + xb) & 0x1ff;
                    const uint16_t attr = ram.w(0x6000 + size_t((sy >> 3) * 64 + (sx >> 3)));
                    int px = sx & 7, py = sy & 7;
                    if (attr & 0x4000) px = 7 - px;
                    if (attr & 0x8000) py = 7 - py;
                    const uint16_t wd = ram.w(0x7000 + size_t(attr & 0xff) * 16 + size_t(py) * 2 + size_t(px >> 2));
                    const int pix = (wd >> (4 * (px & 3))) & 0xf;
                    const uint16_t v = uint16_t(((((attr >> 8) & 0x3f) << 4) + pix) | (pix ? 0 : 0x8000));
                    const int Xe = std::min(c.w, (nx + 1) * s + shift);
                    for (; X < Xe; ++X) line[size_t(X)] = v;
                }
            } else {
                if (!bg_) return;
                const int L = layer;
                const int z = ctrl[0x08 + L];
                const uint32_t zoomx = uint32_t(0x10000 - (z & 0xff00));
                const uint32_t zoomy = uint32_t(0x10000 - ((z & 0xff) - 0x7f) * 512);
                const uint32_t bgscrollx = uint32_t(-(int(ctrl[L]) + 4 * L)) & 0xffff;
                const uint32_t bgscrolly = ctrl[4 + L];
                uint32_t x_index, x_step;
                int src_y;
                if (L < 2 && zoomx == 0x10000 && zoomy == 0x10000) {
                    // plain tilemap with row scroll (MAME draws these through the tilemap)
                    src_y = int((uint32_t(y - y_offset) + bgscrolly) & 0x1ff);
                    const uint32_t rs = ram.w(scroll_base + uint32_t(src_y));
                    x_index = (uint32_t(x_offset) + bgscrollx - rs) << 16;
                    x_step = 0x10000;
                } else {
                    uint32_t sx = ((bgscrollx + 15 + uint32_t(L) * 4) << 16) + (uint32_t(255 - (ctrl[0x10 + L] & 0xff)) << 8);
                    sx += uint32_t(x_offset - 15 - L * 4) * zoomx;
                    const uint32_t y_index = (bgscrolly << 16) + (uint32_t(ctrl[0x14 + L] & 0xff) << 8) +
                                             uint32_t(y - y_offset) * zoomy;
                    int row_zoom = 0;
                    if (L < 2) {
                        src_y = int((y_index >> 16) & 0x1ff);
                    } else {
                        src_y = int(((y_index >> 16) + ram.w(colscroll_base + uint32_t((y - y_offset) & 0x1ff))) & 0x1ff);
                        if (pri_reg & (L - 1)) row_zoom = ram.w(rowzoom_base + uint32_t(src_y));
                    }
                    x_index = sx - (uint32_t(ram.w(scroll_base + uint32_t(src_y))) << 16) -
                              ((uint32_t(ram.w(scroll_base + 0x800 + uint32_t(src_y))) << 8) & 0xffff);
                    x_step = zoomx;
                    if (L >= 2) {
                        x_index -= uint32_t(x_offset - 0x1f + L * 4) * (uint32_t(row_zoom & 0xff) << 8);
                        if (row_zoom) {
                            if (!(row_zoom & 0xff00)) x_step -= uint32_t(row_zoom * 256) & 0xffff;
                            else x_step -= uint32_t((row_zoom & 0xff) * 256) & 0xffff;
                        }
                    }
                }
                const int ty = src_y >> 4, py0 = src_y & 15;
                // a transparent layer row whose tiles are all empty draws nothing
                if (!opaque) {
                    bool any = false;
                    for (int tx = 0; tx < map_w && !any; ++tx) {
                        const uint32_t code = ram.w(map_base + uint32_t(ty * map_w + tx) * 2 + 1) & 0x7fff;
                        any = !bg_->empty[code % uint32_t(bg_->count)];
                    }
                    if (!any) { row_empty = true; continue; }
                }
                row_empty = false;
                int last_tile = -1;
                const uint8_t* tp = nullptr;
                uint16_t color = 0;
                bool fx = false;
                int py = 0;
                auto sample = [&](uint32_t sxp) -> uint16_t {
                    const int tile = ty * map_w + int(sxp >> 4);
                    if (tile != last_tile) {
                        last_tile = tile;
                        const uint16_t attr = ram.w(map_base + uint32_t(tile) * 2);
                        const uint32_t code = ram.w(map_base + uint32_t(tile) * 2 + 1) & 0x7fff;
                        tp = bg_->tile(code);
                        color = uint16_t((attr & 0xff) << 4);
                        fx = (attr & 0x4000) != 0;
                        py = (attr & 0x8000) ? 15 - py0 : py0;
                    }
                    int px = int(sxp & 15);
                    if (fx) px = 15 - px;
                    const int pix = tp[py * 16 + px];
                    return uint16_t((color + pix) | (pix ? 0 : 0x8000));
                };
                if (x_step == 0x10000) {
                    // 1:1 row: one sample per native pixel, repeated 's' times
                    const int nx0 = floor_div(0 - shift, s);
                    int X = 0;
                    for (int nx = nx0; X < c.w; ++nx) {
                        const uint16_t v = sample(((x_index >> 16) + uint32_t(nx)) & wmask);
                        const int Xe = std::min(c.w, (nx + 1) * s + shift);
                        for (; X < Xe; ++X) line[size_t(X)] = v;
                    }
                } else {
                    // zoomed row: sample at output resolution, position
                    // x_index + (X - shift) * x_step / s in 32.16 fixed point
                    const int64_t step = (int64_t(x_step) << 16) / s;
                    int64_t pos = (int64_t(x_index) << 16) + int64_t(-shift) * step;
                    for (int X = 0; X < c.w; ++X, pos += step)
                        line[size_t(X)] = sample(uint32_t(pos >> 32) & wmask);
                }
            }
        }
        if (row_empty) continue;
        uint16_t* dp = c.pen.data() + size_t(Y) * c.w;
        uint8_t* pp = c.pri.data() + size_t(Y) * c.w;
        for (int X = 0; X < c.w; ++X) {
            const uint16_t v = line[size_t(X)];
            if (!(v & 0x8000) || opaque) { dp[X] = v & 0x7fff; pp[X] |= pri_or; }
        }
    }
}

} // namespace vp::taitoz
