// Pseudo Scaler 86 - on-screen messages (setting changes), drawn with a
// built-in 5x7 font so no font files are needed. In stereo modes the text is
// drawn into both eyes with the HUD's parallax, so it sits at the HUD's depth.
#pragma once
#include <cstdint>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

#include "frontend/paint.h"

namespace vp {

class Osd {
public:
    void show(const std::string& text, double seconds = 2.5)
    {
        text_ = text;
        for (auto& c : text_) c = char(std::toupper(static_cast<unsigned char>(c)));
        remaining_ = seconds;
        total_ = seconds;
    }
    void tick(double dt) { remaining_ = std::max(0.0, remaining_ - dt); }
    bool visible() const { return remaining_ > 0.0 && !text_.empty(); }

    // Draw into an eye's rectangle. xscale < 1 squeezes horizontally (half
    // side-by-side), yscale < 1 squeezes vertically (half top-and-bottom),
    // so the text looks normal once the display re-expands that eye.
    // dx shifts the text horizontally (output pixels) to give it parallax.
    template <class P, class R>
    void draw(const P& p, const R& eye, float xscale = 1.0f, float yscale = 1.0f, float dx = 0.0f) const
    {
        if (!visible()) return;
        const float fade = float(std::min(1.0, remaining_ / 0.5)); // fade out over the last half second
        // pixel size relative to the eye's height: text ~3.5% of the picture height
        const float px = crisp_px(float(eye.h) / yscale * 0.005f, xscale, yscale);
        const float cw = 6 * px * xscale, chh = 8 * px * yscale;
        const float tw = cw * float(text_.size()) - px * xscale;
        // lower right, just above the game's "STAGE" text, clear of the car
        const float x0 = std::round(float(eye.x) + float(eye.w) * 0.97f - tw + dx);
        const float y0 = std::round(float(eye.y) + float(eye.h) * 0.845f);
        p.fill({x0 - 4 * px * xscale, y0 - 3 * px * yscale, tw + 8 * px * xscale, chh + 4 * px * yscale}, Rgba{0, 0, 0, uint8_t(170 * fade)});
        draw_text(p, x0, y0, px, xscale, yscale, text_, Rgba{255, 230, 90, uint8_t(255 * fade)});
    }

private:
    std::string text_;
    double remaining_ = 0.0, total_ = 0.0;
};

} // namespace vp
