#include <algorithm>
#include <string>
#include <cstdint>
#include "video/stereo.h"

#include <cstdio>
#include <vector>

namespace vp::stereo {

const char* mode_name(Mode m)
{
    switch (m) {
        case Mode::Off:          return "off";
        case Mode::HalfSBS:      return "half side-by-side";
        case Mode::HalfSBSCross: return "half side-by-side (cross-eye)";
        case Mode::HalfTAB:      return "half top-and-bottom";
        case Mode::FullSBS:      return "full side-by-side";
        case Mode::Anaglyph:     return "anaglyph (red/cyan)";
        default:                 return "?";
    }
}

Eye make_eye(const Settings& s, int sign)
{
    Eye e;
    e.sign = s.enabled() ? sign : 0;
    e.separation = float(std::clamp(s.depth, 0, 50)) * std::clamp(s.strength, 0.0f, 1.0f);
    e.inv_hud = 1.0f - float(std::clamp(s.hud, 0, 100)) / 100.0f;
    e.inv_max = 1.0f + float(std::clamp(s.popout, 0, 200)) / 100.0f;
    return e;
}

// ---------------------------------------------------------------------------
// RoadDepth
// ---------------------------------------------------------------------------

void RoadDepth::begin(int lines)
{
    lines_ = std::clamp(lines, 0, MAX_LINES);
    samples_ = 0;
    for (int r = 0; r < MAX_ROADS; ++r)
        for (int y = 0; y < lines_; ++y) width_[r][y] = 0.0f;
}

void RoadDepth::set_line(int road, int line, float width_px)
{
    if (road < 0 || road >= MAX_ROADS || line < 0 || line >= lines_) return;
    width_[road][line] = width_px > 0.0f ? width_px : 0.0f;
}

void RoadDepth::add_sample(int line, float inv)
{
    if (samples_ < MAX_SAMPLES && line >= 0 && line < lines_ && inv > 0.0f) {
        sample_line_[samples_] = line;
        sample_inv_[samples_] = inv;
        ++samples_;
    }
}

float RoadDepth::width_at(int line) const
{
    if (line < 0 || line >= lines_) return 0.0f;
    if (width_[0][line] > 0.0f) return width_[0][line];
    return width_[1][line];
}

void RoadDepth::solve()
{
    active_ = false;
    for (int y = 0; y < lines_ && !active_; ++y) active_ = width_at(y) > 0.0f;
    if (!active_) {
        for (int r = 0; r < MAX_ROADS; ++r)
            for (int y = 0; y < lines_; ++y) inv_[r][y] = INV_SCREEN;
        used_samples_ = 0;
        return;
    }

    // Fallback reference: the road nearest the camera (lowest road line on
    // screen), roughly where the player's vehicle meets the road.
    fallback_ = 0.0f;
    for (int y = lines_ - 1; y >= lines_ / 2 && fallback_ <= 0.0f; --y) fallback_ = width_at(y);

    // Calibration: a sprite standing on the ground at line y with inverse
    // depth inv must be at the road's depth there:  width(y) / ref == inv.
    std::vector<float> est;
    est.reserve(size_t(samples_));
    for (int i = 0; i < samples_; ++i) {
        const float w = width_at(sample_line_[i]);
        if (w > 2.0f && sample_inv_[i] > 0.05f) est.push_back(w / sample_inv_[i]);
    }
    used_samples_ = int(est.size());
    if (est.size() >= 3) {
        std::nth_element(est.begin(), est.begin() + long(est.size() / 2), est.end());
        float e = est[est.size() / 2];
        if (fallback_ > 0.0f) e = std::clamp(e, fallback_ * 0.5f, fallback_ * 2.0f);
        ref_ = (ref_ <= 0.0f) ? e : ref_ + 0.1f * (e - ref_);
    } else if (ref_ <= 0.0f) {
        ref_ = fallback_;
    }

    const float ref = ref_ > 0.0f ? ref_ : 1.0f;
    for (int r = 0; r < MAX_ROADS; ++r) {
        for (int y = 0; y < lines_; ++y) {
            float w = width_[r][y];
            if (w <= 0.0f) w = width_at(y); // borrow the other road's depth on this line
            inv_[r][y] = w > 0.0f ? (w / ref) : INV_FAR;
        }
    }
}

void RoadDepth::set_line_inv(int road, int line, float v)
{
    direct_ = true;
    if (road < 0 || road >= MAX_ROADS || line < 0 || line >= lines_) return;
    width_[road][line] = v > 0.0f ? v : 0.0f; // stores inv directly in direct mode
}

void RoadDepth::finish_direct()
{
    active_ = false;
    for (int y = 0; y < lines_ && !active_; ++y) active_ = width_at(y) > 0.0f;
    for (int r = 0; r < MAX_ROADS; ++r)
        for (int y = 0; y < lines_; ++y) {
            float v = width_[r][y];
            if (v <= 0.0f) v = width_at(y); // borrow the other road's depth on this line
            inv_[r][y] = active_ ? (v > 0.0f ? v : INV_FAR) : INV_SCREEN;
        }
    used_samples_ = 0;
}

float RoadDepth::inv(int road, int line) const
{
    if (road < 0 || road >= MAX_ROADS || line < 0 || line >= lines_) return INV_SCREEN;
    return inv_[road][line];
}

std::string RoadDepth::debug() const
{
    char buf[256];
    auto at = [&](int y) { return inv(0, std::clamp(y, 0, std::max(lines_ - 1, 0))); };
    if (direct_) {
        std::snprintf(buf, sizeof buf, "road depth (direct): active=%d inv@1/2=%.2f inv@3/4=%.2f inv@bottom=%.2f",
                      active_ ? 1 : 0, at(lines_ / 2), at(lines_ * 3 / 4), at(lines_ - 8));
        return buf;
    }
    std::snprintf(buf, sizeof buf, "road depth: active=%d ref=%.1f fallback=%.1f samples=%d inv@1/2=%.2f inv@3/4=%.2f inv@bottom=%.2f",
                  active_ ? 1 : 0, ref_, fallback_, used_samples_, at(lines_ / 2), at(lines_ * 3 / 4), at(lines_ - 8));
    return buf;
}

// ---------------------------------------------------------------------------
// compose
// ---------------------------------------------------------------------------

static inline uint32_t avg2(uint32_t a, uint32_t b)
{
    // per-channel average of two RGBA pixels
    return ((a & 0xfefefefeu) >> 1) + ((b & 0xfefefefeu) >> 1) + (a & b & 0x01010101u);
}

void compose(Mode m, const Image& L, const Image& R, Image& out)
{
    const int w = L.w, h = L.h;
    switch (m) {
        case Mode::HalfSBS:
        case Mode::HalfSBSCross: {
            out.resize(w, h);
            const Image& a = (m == Mode::HalfSBSCross) ? R : L;
            const Image& b = (m == Mode::HalfSBSCross) ? L : R;
            const int hw = w / 2;
            for (int y = 0; y < h; ++y) {
                uint32_t* d = out.row(y);
                const uint32_t* sa = a.row(y);
                const uint32_t* sb = b.row(y);
                for (int x = 0; x < hw; ++x) d[x] = avg2(sa[x * 2], sa[std::min(x * 2 + 1, w - 1)]);
                for (int x = 0; x < w - hw; ++x) d[hw + x] = avg2(sb[x * 2], sb[std::min(x * 2 + 1, w - 1)]);
            }
            break;
        }
        case Mode::HalfTAB: {
            out.resize(w, h);
            const int hh = h / 2;
            for (int y = 0; y < hh; ++y) {
                const uint32_t* s0 = L.row(y * 2);
                const uint32_t* s1 = L.row(std::min(y * 2 + 1, h - 1));
                uint32_t* d = out.row(y);
                for (int x = 0; x < w; ++x) d[x] = avg2(s0[x], s1[x]);
            }
            for (int y = 0; y < h - hh; ++y) {
                const uint32_t* s0 = R.row(y * 2);
                const uint32_t* s1 = R.row(std::min(y * 2 + 1, h - 1));
                uint32_t* d = out.row(hh + y);
                for (int x = 0; x < w; ++x) d[x] = avg2(s0[x], s1[x]);
            }
            break;
        }
        case Mode::FullSBS: {
            out.resize(w * 2, h);
            for (int y = 0; y < h; ++y) {
                std::copy(L.row(y), L.row(y) + w, out.row(y));
                std::copy(R.row(y), R.row(y) + w, out.row(y) + w);
            }
            break;
        }
        case Mode::Anaglyph: {
            // Dubois-style weights would be better; simple red/cyan with
            // luminance in the red channel keeps colours readable.
            out.resize(w, h);
            for (int y = 0; y < h; ++y) {
                const uint32_t* l = L.row(y);
                const uint32_t* r = R.row(y);
                uint32_t* d = out.row(y);
                for (int x = 0; x < w; ++x) {
                    const uint32_t lp = l[x], rp = r[x];
                    const int lr = lp & 0xff, lg = (lp >> 8) & 0xff, lb = (lp >> 16) & 0xff;
                    const int red = std::min(255, (lr * 77 + lg * 150 + lb * 29) >> 8);
                    d[x] = 0xff000000u | (rp & 0x00ffff00u) | uint32_t(red);
                }
            }
            break;
        }
        default:
            out = L;
            break;
    }
}

} // namespace vp::stereo
