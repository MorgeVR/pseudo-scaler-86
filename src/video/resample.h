// Pseudo Scaler 86 - final picture resampling.
//
// Scales an eye image to exactly the size it occupies on screen, so the GPU
// only copies pixels 1:1. The filter is pixel-area coverage ("box" over the
// exact footprint of each output pixel): when shrinking it averages every
// source pixel underneath (no shimmer or dropped lines, which plain bilinear
// gives when e.g. a 2304-pixel-wide panorama is squeezed into a 960-pixel
// half side-by-side eye), and when enlarging it keeps pixels sharp and only
// blends the one output pixel that straddles a source edge ("sharp
// bilinear"). 'smooth = false' uses nearest-neighbour instead.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>

#include "video/image.h"

namespace vp {

class Resampler {
public:
    void run(const Image& src, int dw, int dh, Image& dst, bool smooth)
    {
        dw = std::max(dw, 1);
        dh = std::max(dh, 1);
        if (dst.w != dw || dst.h != dh) dst.resize(dw, dh);
        if (src.w == dw && src.h == dh) { dst.px = src.px; return; }
        if (!smooth) {
            for (int y = 0; y < dh; ++y) {
                const uint32_t* s = src.row(int((int64_t(y) * src.h) / dh));
                uint32_t* d = dst.row(y);
                for (int x = 0; x < dw; ++x) d[x] = s[(int64_t(x) * src.w) / dw];
            }
            return;
        }
        build(src.w, dw, xt_);
        build(src.h, dh, yt_);
        // channel planes, 8.8 fixed point after the horizontal pass
        tr_.resize(size_t(dw) * size_t(src.h));
        tg_.resize(tr_.size());
        tb_.resize(tr_.size());
        parallel(src.h, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                const uint32_t* sp = src.row(y);
                uint16_t* R = tr_.data() + size_t(y) * size_t(dw);
                uint16_t* G = tg_.data() + size_t(y) * size_t(dw);
                uint16_t* B = tb_.data() + size_t(y) * size_t(dw);
                for (int x = 0; x < dw; ++x) {
                    const uint32_t k0 = xt_.start[size_t(x)], k1 = xt_.start[size_t(x) + 1];
                    if (k1 - k0 == 1) {
                        const uint32_t p = sp[xt_.idx[k0]];
                        R[x] = uint16_t((p & 0xff) << 8); G[x] = uint16_t(p & 0xff00); B[x] = uint16_t((p >> 8) & 0xff00);
                        continue;
                    }
                    uint32_t r = 0, g = 0, b = 0;
                    for (uint32_t k = k0; k < k1; ++k) {
                        const uint32_t p = sp[xt_.idx[k]], w = xt_.w[k];
                        r += (p & 0xff) * w; g += ((p >> 8) & 0xff) * w; b += ((p >> 16) & 0xff) * w;
                    }
                    R[x] = uint16_t(std::min<uint32_t>(r >> 8, 0xffff));
                    G[x] = uint16_t(std::min<uint32_t>(g >> 8, 0xffff));
                    B[x] = uint16_t(std::min<uint32_t>(b >> 8, 0xffff));
                }
            }
        });
        // vertical pass: row-wise accumulation (vectorises)
        parallel(dh, [&](int y0, int y1) {
            std::vector<uint32_t> ar(static_cast<size_t>(dw)), ag(static_cast<size_t>(dw)), ab(static_cast<size_t>(dw));
            for (int y = y0; y < y1; ++y) {
                std::fill(ar.begin(), ar.end(), 0u); std::fill(ag.begin(), ag.end(), 0u); std::fill(ab.begin(), ab.end(), 0u);
                if (yt_.start[size_t(y) + 1] - yt_.start[size_t(y)] == 1) { // one source row: just pack it
                    const size_t off = size_t(yt_.idx[yt_.start[size_t(y)]]) * size_t(dw);
                    uint32_t* d = dst.row(y);
                    for (int x = 0; x < dw; ++x) {
                        const uint32_t r = (tr_[off + size_t(x)] + 128u) >> 8, g = (tg_[off + size_t(x)] + 128u) >> 8, b = (tb_[off + size_t(x)] + 128u) >> 8;
                        d[x] = 0xff000000u | (std::min(255u, b) << 16) | (std::min(255u, g) << 8) | std::min(255u, r);
                    }
                    continue;
                }
                for (uint32_t k = yt_.start[size_t(y)]; k < yt_.start[size_t(y) + 1]; ++k) {
                    const size_t off = size_t(yt_.idx[k]) * size_t(dw);
                    const uint32_t w = yt_.w[k] >> 4; // 12-bit weight keeps the sums in 32 bits
                    const uint16_t* R = tr_.data() + off; const uint16_t* G = tg_.data() + off; const uint16_t* B = tb_.data() + off;
                    for (int x = 0; x < dw; ++x) { ar[size_t(x)] += R[x] * w; ag[size_t(x)] += G[x] * w; ab[size_t(x)] += B[x] * w; }
                }
                uint32_t* d = dst.row(y);
                for (int x = 0; x < dw; ++x) {
                    const uint32_t r = std::min(255u, (ar[size_t(x)] + (1u << 19)) >> 20);
                    const uint32_t g = std::min(255u, (ag[size_t(x)] + (1u << 19)) >> 20);
                    const uint32_t b = std::min(255u, (ab[size_t(x)] + (1u << 19)) >> 20);
                    d[x] = 0xff000000u | (b << 16) | (g << 8) | r;
                }
            }
        });
    }

private:
    struct Table {
        int n = -1, m = -1;
        std::vector<uint32_t> start, idx, w; // weights sum to 65536 per output pixel
    };
    // Coverage of source pixels [0, n) by each of m output pixels.
    static void build(int n, int m, Table& t)
    {
        if (t.n == n && t.m == m) return;
        t.n = n; t.m = m;
        t.start.assign(size_t(m) + 1, 0);
        t.idx.clear(); t.w.clear();
        const double scale = double(n) / double(m);
        for (int o = 0; o < m; ++o) {
            t.start[size_t(o)] = uint32_t(t.idx.size());
            const double a = o * scale, b = (o + 1) * scale;
            const int i0 = int(a), i1 = std::min(n - 1, int(std::ceil(b) - 1));
            uint32_t sum = 0;
            const size_t first = t.idx.size();
            for (int i = i0; i <= i1; ++i) {
                const double cov = std::min(b, double(i + 1)) - std::max(a, double(i));
                if (cov <= 0) continue;
                const uint32_t w = uint32_t(cov / scale * 65536.0 + 0.5);
                t.idx.push_back(uint32_t(i));
                t.w.push_back(w);
                sum += w;
            }
            if (t.idx.size() == first) { t.idx.push_back(uint32_t(std::min(i0, n - 1))); t.w.push_back(65536); sum = 65536; }
            t.w.back() += 65536 - sum; // exact normalisation
        }
        t.start[size_t(m)] = uint32_t(t.idx.size());
    }
    // run f(begin, end) over [0, n) on a few threads
    template <class F> static void parallel(int n, F&& f)
    {
        const int hw = int(std::thread::hardware_concurrency());
        const int parts = std::clamp(hw / 2, 1, 4);
        if (parts == 1 || n < 64) { f(0, n); return; }
        std::vector<std::thread> ts;
        for (int i = 1; i < parts; ++i) ts.emplace_back([&, i] { f(n * i / parts, n * (i + 1) / parts); });
        f(0, n / parts);
        for (auto& t : ts) t.join();
    }
    Table xt_, yt_;
    std::vector<uint16_t> tr_, tg_, tb_;
};

} // namespace vp
