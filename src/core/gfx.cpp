#include <cstdint>
#include "core/gfx.h"

namespace vp {

GfxSet decode_gfx(const GfxLayout& L, const uint8_t* data, size_t size)
{
    GfxSet g;
    g.width = L.width;
    g.height = L.height;
    g.count = int((size * 8) / L.char_increment);
    g.pixels.assign(size_t(g.count) * L.width * L.height, 0);
    g.empty.assign(size_t(g.count), 1);

    auto bit = [&](uint64_t b) -> int {
        const uint64_t byte = b >> 3;
        if (byte >= size) return 0;
        return (data[byte] >> (7 - (b & 7))) & 1;
    };

    for (int c = 0; c < g.count; ++c) {
        const uint64_t base = uint64_t(c) * L.char_increment;
        uint8_t* out = g.pixels.data() + size_t(c) * L.width * L.height;
        bool any = false;
        for (int y = 0; y < L.height; ++y) {
            for (int x = 0; x < L.width; ++x) {
                int v = 0;
                for (int p = 0; p < L.planes; ++p) {
                    if (bit(base + L.plane_offsets[p] + L.x_offsets[x] + L.y_offsets[y]))
                        v |= 1 << (L.planes - 1 - p);
                }
                out[y * L.width + x] = uint8_t(v);
                any |= v != 0;
            }
        }
        g.empty[size_t(c)] = any ? 0 : 1;
    }
    return g;
}

} // namespace vp
