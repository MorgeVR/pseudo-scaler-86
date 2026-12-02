// Pseudo Scaler 86 - Taito TC0480SCP tilemap generator (Double Axle, Racing
// Beat). Four 16x16 background layers from ROM with zoom and row scroll (BG2
// and BG3 also row zoom and column scroll) plus an 8x8 text layer whose
// characters live in RAM. Geometry follows MAME's tc0480scp.cpp (BSD-3,
// Nicola Salmoria); screen flip is not used by the Taito Z games and is not
// implemented.
//
// Drawn natively at the canvas scale: zoomed layers are sampled at output
// resolution, so they stay smooth when the picture is rendered larger.
#pragma once
#include <vector>
#include <cstdint>

#include "core/gfx.h"
#include "core/state.h"
#include "machines/taitoz/chips.h"
#include "video/canvas.h"

namespace vp::taitoz {

class TC0480SCP {
public:
    Mem16 ram{0x10000};
    uint16_t ctrl[0x18] = {};
    int x_offset = 0x1f, y_offset = 0x08;      // MAME taito_z: set_offsets(0x1f, 0x08)
    int text_xoffs = 0, text_yoffs = 0;

    void reset() { ram.clear(); for (auto& c : ctrl) c = 0; }
    void set_gfx(const GfxSet* bg) { bg_ = bg; }

    uint16_t ctrl_r16(uint32_t off) const { return ctrl[(off >> 1) % 0x18]; }
    void ctrl_w16(uint32_t off, uint16_t v) { ctrl[(off >> 1) % 0x18] = v; }
    void ctrl_w8(uint32_t off, uint8_t v)
    {
        uint16_t& c = ctrl[(off >> 1) % 0x18];
        c = (off & 1) ? uint16_t((c & 0xff00) | v) : uint16_t((c & 0x00ff) | (v << 8));
    }

    // Layer order, bottom first (MAME get_bg_priority)
    uint16_t bg_priority() const
    {
        static const uint16_t lookup[8] = {0x0123, 0x1230, 0x2301, 0x3012, 0x3210, 0x2103, 0x1032, 0x0321};
        return lookup[(ctrl[0xf] & 0x1c) >> 2];
    }
    int layer_at(int n) const { return (bg_priority() >> (12 - 4 * n)) & 0xf; } // n = 0 (bottom) .. 3

    // Draw a layer (0-3 backgrounds, 4 text). opaque: write pen 0 too.
    // pri_or: OR'd into the priority map. shift: horizontal output pixels.
    // row_shift (optional): per native row (index = row - c.y0) shift replacing 'shift'.
    void draw(int layer, Canvas& c, bool opaque, uint8_t pri_or, int shift, const int* row_shift = nullptr) const;

    void save(StateWriter& w) const { w.blob(ram.b); w.bytes(ctrl, sizeof ctrl); }
    bool load(StateReader& r)
    {
        std::vector<uint8_t> b;
        r.blob(b);
        r.bytes(ctrl, sizeof ctrl);
        if (b.size() != ram.b.size()) return false;
        ram.b = b;
        return true;
    }

private:
    const GfxSet* bg_ = nullptr;
};

} // namespace vp::taitoz
