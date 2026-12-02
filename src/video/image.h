// Pseudo Scaler 86 - RGBA image and PNG output
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace vp {

// 0xAABBGGRR in memory order R,G,B,A (matches SDL_PIXELFORMAT_ABGR8888 / RGBA32 on little-endian)
struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;

    void resize(int width, int height) { w = width; h = height; px.assign(size_t(w) * h, 0xff000000u); }
    uint32_t* row(int y) { return px.data() + size_t(y) * w; }
    const uint32_t* row(int y) const { return px.data() + size_t(y) * w; }
};

inline uint32_t rgba(uint8_t r, uint8_t g, uint8_t b) { return 0xff000000u | (uint32_t(b) << 16) | (uint32_t(g) << 8) | r; }

bool write_png(const std::string& path, const Image& img);

} // namespace vp
