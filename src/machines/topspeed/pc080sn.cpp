#include <functional>
#include <cstdint>
#include "machines/topspeed/pc080sn.h"

#include <algorithm>
#include <vector>

namespace vp::topspeed {

static constexpr int Y_OFFS = 8;

uint16_t road_pixel_color(uint16_t pixel, uint16_t color)
{
    const uint16_t pixel_type = pixel % 0x10;
    uint16_t road_body_color = uint16_t((pixel & 0x7ff0) + 4);
    uint16_t off_road_color = uint16_t(road_body_color + 1);
    if ((color & 0xffe0) == 0xffe0) {
        pixel = uint16_t(pixel + 10); // tunnel colours
        road_body_color = uint16_t(road_body_color + 10);
        off_road_color = uint16_t(off_road_color + 10);
    } else {
        if (color & 0x10) road_body_color = uint16_t(road_body_color + 5);
        if (color & 0x02) off_road_color = uint16_t(off_road_color + 5);
    }
    switch (pixel_type) {
        case 0x01: if (color & 0x08) pixel = road_body_color; break; // centre lines
        case 0x02: if (color & 0x08) pixel = road_body_color; break; // inner edge
        case 0x03: if (color & 0x04) pixel = road_body_color; break; // outer edge
        case 0x04: pixel = road_body_color; break;                    // road body
        case 0x05: pixel = off_road_color; break;                     // off road
        default: break;
    }
    return pixel;
}

uint16_t PC080SN::tile_pixel(int layer, int sx, int sy) const
{
    const uint32_t base = layer ? 0x4000 : 0x0000;
    const uint32_t idx = uint32_t(((sy & 511) >> 3) * 64 + ((sx & 511) >> 3));
    const uint16_t attr = ram.w(base + idx * 2);
    const uint16_t code = ram.w(base + idx * 2 + 1) & 0x3fff;
    int px = sx & 7, py = sy & 7;
    if (attr & 0x4000) px = 7 - px;
    if (attr & 0x8000) py = 7 - py;
    const int pix = gfx_ ? gfx_->tile(code)[py * 8 + px] : 0;
    return uint16_t((((attr & 0x1ff) << 4) + pix) | (pix ? 0 : 0x8000));
}

int PC080SN::pixel(int layer, int x, int y) const
{
    const int src_y = (y + scroll_y(layer) - Y_OFFS) & 0x1ff;
    const int row = (src_y - scroll_y(layer)) & 0x1ff;
    const uint32_t rs = layer ? 0x6000 : 0x2000;
    const int src_x = x + scroll_x(layer) + 16 - int16_t(ram.w(rs + uint32_t(row)));
    const uint16_t v = tile_pixel(layer, src_x, src_y);
    return (v & 0x8000) ? -1 : int(v);
}

void PC080SN::draw(Canvas& c, const DrawParams& p, const std::function<int(int)>& shift_for_row) const
{
    const int s = c.scale;
    const int layer = p.layer & 1;
    const uint32_t rs_base = layer ? 0x6000 : 0x2000;
    static thread_local std::vector<uint16_t> line;

    int cached_row = -1, nx_min = 0, span = 0, shift = 0;
    for (int Y = 0; Y < c.h; ++Y) {
        const int y = c.native_row(Y); // MAME bitmap row
        if (y != cached_row) {
            cached_row = y;
            shift = shift_for_row(y);
            nx_min = floor_div(0 - shift, s);
            const int nx_max = floor_div(c.w - 1 - shift, s);
            span = nx_max - nx_min + 1;
            line.resize(size_t(span));
            const int src_y = (y + scroll_y(layer) - Y_OFFS) & 0x1ff;
            const int row = (src_y - scroll_y(layer)) & 0x1ff;
            const int xbase = scroll_x(layer) + 16 - int16_t(ram.w(rs_base + uint32_t(row)));
            const uint16_t color = p.raster ? p.raster[(row + Y_OFFS - 2) & 0xff] : 0;
            for (int i = 0; i < span; ++i) {
                uint16_t v = tile_pixel(layer, nx_min + i + xbase, src_y);
                if (p.raster && !(v & 0x8000)) v = road_pixel_color(v, color);
                line[size_t(i)] = v;
            }
        }
        uint16_t* dp = c.pen.data() + size_t(Y) * c.w;
        uint8_t*  pp = c.pri.data() + size_t(Y) * c.w;
        int X = 0;
        for (int i = 0; i < span; ++i) {
            const int Xend = std::min(c.w, (nx_min + i + 1) * s + shift);
            const uint16_t v = line[size_t(i)];
            if (!(v & 0x8000) || p.opaque) {
                const uint16_t pen = v & 0x7fff;
                for (; X < Xend; ++X) {
                    dp[X] = pen;
                    pp[X] = p.pri_assign ? p.pri : uint8_t(pp[X] | p.pri);
                }
            } else {
                X = std::max(X, Xend);
            }
        }
    }
}

} // namespace vp::topspeed
