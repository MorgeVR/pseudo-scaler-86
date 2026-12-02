// Pseudo Scaler 86 - tile graphics decoding.
//
// GfxLayout uses the same convention as MAME's gfx_layout, so layouts can be
// transcribed from documentation directly: bit offsets count from the most
// significant bit of byte 0, and plane 0 is the most significant bit of the
// resulting pixel value.
#pragma once
#include <cstdint>
#include <vector>

namespace vp {

struct GfxLayout {
    int width, height;
    int planes;
    std::vector<uint32_t> plane_offsets;
    std::vector<uint32_t> x_offsets;
    std::vector<uint32_t> y_offsets;
    uint32_t char_increment; // bits per element
};

// Decoded tiles: one byte per pixel, 'count' tiles of width*height.
struct GfxSet {
    int width = 0, height = 0, count = 0;
    std::vector<uint8_t> pixels;

    const uint8_t* tile(uint32_t code) const
    {
        return pixels.data() + size_t(code % uint32_t(count)) * size_t(width * height);
    }
    // true if every pixel of the tile is 0 (fast skip for transparent tiles)
    std::vector<uint8_t> empty;
};

GfxSet decode_gfx(const GfxLayout& layout, const uint8_t* data, size_t size);

} // namespace vp
