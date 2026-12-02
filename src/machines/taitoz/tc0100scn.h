// Pseudo Scaler 86 - Taito TC0100SCN tilemap generator (standard-width mode).
//
// Layers: 0 = BG0 (64x64, 8x8 ROM tiles, row scroll)
//         1 = BG1 (64x64, 8x8 ROM tiles, row + column scroll)
//         2 = FG0 text (64x64, 8x8 2bpp characters from RAM)
// Geometry matches MAME's taitoic.c with x_offset = y_offset = 0.
#pragma once
#include <cstdint>

#include "core/gfx.h"
#include "machines/taitoz/chips.h"
#include "video/canvas.h"

namespace vp::taitoz {

class TC0100SCN {
public:
    Mem16 ram{0x14000};
    uint16_t ctrl[8] = {};

    void reset() { ram.clear(); for (auto& c : ctrl) c = 0; }
    void set_gfx(const GfxSet* bg) { bg_ = bg; }

    // bus access (offsets are byte offsets within the area)
    uint16_t ctrl_r16(uint32_t off) const { return ctrl[(off >> 1) & 7]; }
    void ctrl_w16(uint32_t off, uint16_t v) { ctrl[(off >> 1) & 7] = v; }
    void ctrl_w8(uint32_t off, uint8_t v)
    {
        uint16_t& c = ctrl[(off >> 1) & 7];
        c = (off & 1) ? uint16_t((c & 0xff00) | v) : uint16_t((c & 0x00ff) | (v << 8));
    }

    int  bottom_layer() const { return (ctrl[6] & 0x8) >> 3; }
    bool disabled(int layer) const { return (ctrl[6] & 0xf7) & (1 << layer); }
    bool double_width() const { return (ctrl[6] & 0x10) != 0; }

    // Draw a layer. opaque: write pen 0 too. pri_or: OR'd into the priority map
    // where a pixel is drawn. shift: horizontal offset in output pixels.
    // Returns false if the layer is disabled.
    // row_shift (optional): per native row (index = row - c.y0) shift that
    // replaces 'shift', for layers that show a ground plane.
    bool draw(int layer, Canvas& c, bool opaque, uint8_t pri_or, int shift, const int* row_shift = nullptr) const;

private:
    const GfxSet* bg_ = nullptr;
};

} // namespace vp::taitoz
