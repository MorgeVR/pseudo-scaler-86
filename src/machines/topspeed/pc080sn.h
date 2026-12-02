// Pseudo Scaler 86 - Taito PC080SN tilemap generator (as used in Top Speed).
//
// Two 64x64 layers of 8x8 tiles (512x512 px) with per-row horizontal scroll.
// RAM (word offsets): 0x0000 layer 0 tiles (attr, code pairs), 0x2000 layer 0
// row scroll, 0x4000 layer 1 tiles, 0x6000 layer 1 row scroll. Geometry
// follows MAME taitoic.c with x_offset 0 and y_offset 8 (Top Speed).
//
// Top Speed draws its road with two of these layers and recolours each line
// from a raster colour table ("special" draw, MAME topspeed_custom_draw).
#pragma once
#include <cstdint>
#include <functional>

#include "core/gfx.h"
#include "machines/taitoz/chips.h"
#include "video/canvas.h"

namespace vp::topspeed {

class PC080SN {
public:
    taitoz::Mem16 ram{0x10000};
    uint16_t ctrl[8] = {};

    void reset() { ram.clear(); for (auto& c : ctrl) c = 0; }
    void set_gfx(const GfxSet* g) { gfx_ = g; }

    void xscroll_w(int i, uint16_t v) { ctrl[i & 1] = v; }
    void yscroll_w(int i, uint16_t v) { ctrl[2 + (i & 1)] = v; }
    void ctrl_w(int i, uint16_t v) { ctrl[4 + (i & 3)] = v; }

    int scroll_x(int layer) const { return -int16_t(ctrl[layer & 1]); }
    int scroll_y(int layer) const { return -int16_t(ctrl[2 + (layer & 1)]); }

    struct DrawParams {
        int layer = 0;
        bool opaque = false;        // draw pen 0 too
        bool pri_assign = false;    // special draw: priority = pri (else |= pri)
        uint8_t pri = 0;
        const uint16_t* raster = nullptr; // road colour control (256 words) for special draw
    };
    // shift_for_row(bitmap_row) -> horizontal shift in output pixels
    void draw(Canvas& c, const DrawParams& p, const std::function<int(int)>& shift_for_row) const;

    // Pen at a native screen position (bitmap row y, column x), or -1 if transparent.
    int pixel(int layer, int x, int y) const;

private:
    uint16_t tile_pixel(int layer, int sx, int sy) const; // pen | 0x8000 if transparent
    const GfxSet* gfx_ = nullptr;
};

// MAME topspeed_get_road_pixel_color
uint16_t road_pixel_color(uint16_t pixel, uint16_t color);

} // namespace vp::topspeed
