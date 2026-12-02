// Pseudo Scaler 86 - Konami 051316 PSAC: a 32x32 map of 16x16 tiles
// (512x512 pixels) drawn with an affine transform (zoom / rotation /
// distortion). Follows MAME's k051316 device (BSD-3). The chip runs two
// 24-bit counters: start values, per-pixel and per-line increments; the
// map position is counter / 2^11.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

#include "core/state.h"

namespace vp::konami {

class K051316 {
public:
    // graphics: 4bpp 16x16 tiles, 128 bytes each, high nibble first
    void set_gfx(const std::vector<uint8_t>& rom)
    {
        tiles_ = int(rom.size() / 128);
        pix_.assign(size_t(tiles_) * 256, 0);
        for (int t = 0; t < tiles_; ++t)
            for (int i = 0; i < 256; ++i) {
                const uint8_t b = rom[size_t(t) * 128 + size_t(i >> 1)];
                pix_[size_t(t) * 256 + size_t(i)] = (i & 1) ? (b & 15) : (b >> 4);
            }
    }
    void set_offsets(int dx, int dy) { dx_ = dx; dy_ = dy; }
    void set_wrap(bool w) { wrap_ = w; }
    void reset() { std::memset(ram_, 0, sizeof ram_); std::memset(ctrl_, 0, sizeof ctrl_); flipx_en_ = flipy_en_ = false; }

    uint8_t read(int off) const { return ram_[off & 0x7ff]; }
    void write(int off, uint8_t v) { ram_[off & 0x7ff] = v; }
    void ctrl_w(int off, uint8_t v)
    {
        off &= 0x1f;
        if (off == 0x0e) { flipx_en_ = v & 2; flipy_en_ = v & 4; }
        else if (off < 0x0e) ctrl_[off] = v;
    }

    // Transform for a frame: map position (in 1/65536 pixel) of native
    // screen point (x, y) is (sx + x*xx + y*yx, sy + x*xy + y*yy).
    struct Xform { int64_t sx, sy, xx, xy, yx, yy; };
    Xform xform() const
    {
        auto s16 = [&](int i) { return int(int16_t(uint16_t((ctrl_[i] << 8) | ctrl_[i + 1]))); };
        int64_t startx = 256LL * s16(0), starty = 256LL * s16(6);
        const int64_t incxx = s16(2), incyx = s16(4), incxy = s16(8), incyy = s16(10);
        startx -= (16 + dy_) * incyx;
        starty -= (16 + dy_) * incyy;
        startx -= (-7 + dx_) * incxx;
        starty -= (-7 + dx_) * incxy;
        return {startx << 5, starty << 5, incxx << 5, incxy << 5, incyx << 5, incyy << 5};
    }

    // Pixel at a map position (16.16); returns false where transparent /
    // outside a non-wrapping map. 'code' / 'color' after the board's
    // callback are given by cb(code, color).
    template <class Cb>
    bool sample(int64_t mx, int64_t my, Cb cb, int& pen) const
    {
        int x = int(mx >> 16), y = int(my >> 16);
        if (wrap_) { x &= 511; y &= 511; }
        else if (x < 0 || x > 511 || y < 0 || y > 511) return false;
        const int idx = (y >> 4) * 32 + (x >> 4);
        int code = ram_[idx], color = ram_[idx + 0x400];
        int px = x & 15, py = y & 15;
        if (flipx_en_ && (color & 0x40)) px = 15 - px;
        if (flipy_en_ && (color & 0x80)) py = 15 - py;
        cb(code, color);
        if (!tiles_) return false;
        const int p = pix_[size_t(code % tiles_) * 256 + size_t(py * 16 + px)];
        if (!p) return false;
        pen = color * 16 + p;
        return true;
    }

    // raw access for fast drawing
    bool wrap() const { return wrap_; }
    int ram_code(int idx) const { return ram_[idx & 0x3ff]; }
    int ram_color(int idx) const { return ram_[(idx & 0x3ff) + 0x400]; }
    bool flipx_enabled() const { return flipx_en_; }
    bool flipy_enabled() const { return flipy_en_; }
    const uint8_t* tile_pixels(int code) const { return tiles_ ? pix_.data() + size_t(code % tiles_) * 256 : nullptr; }

    void save(StateWriter& w) const { w.bytes(ram_, sizeof ram_); w.bytes(ctrl_, sizeof ctrl_); w.put(flipx_en_); w.put(flipy_en_); }
    void load(StateReader& r) { r.bytes(ram_, sizeof ram_); r.bytes(ctrl_, sizeof ctrl_); r.get(flipx_en_); r.get(flipy_en_); }

    const uint8_t* ctrl() const { return ctrl_; }

private:
    uint8_t ram_[0x800] = {};
    uint8_t ctrl_[16] = {};
    bool flipx_en_ = false, flipy_en_ = false;
    bool wrap_ = false;
    int dx_ = 0, dy_ = 0;
    int tiles_ = 0;
    std::vector<uint8_t> pix_;
};

} // namespace vp::konami
