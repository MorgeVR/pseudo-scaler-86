// Pseudo Scaler 86 - in-game settings menu.
//
// Opened with Esc / Tab or the gamepad's Guide button (or Back + Start).
// The game pauses while it is open. Up/Down choose a line, Left/Right change
// a value, Enter / A runs an action, Esc / B / Back closes it. It is drawn
// into each eye like the on-screen messages, at the HUD's depth, so it can
// be used with a headset on.
#pragma once
#include <utility>
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "frontend/osd.h"

namespace vp {

struct MenuItem {
    std::string label;
    std::function<std::string()> value;   // empty: an action line
    std::function<void(int)> adjust;      // Left / Right (-1 / +1); also Enter on value lines
    std::function<void()> activate;       // Enter / A on action lines
    bool separator_before = false;
};

class Menu {
public:
    bool open() const { return open_; }
    void show(std::vector<MenuItem> items, bool new_page = false, std::string title = "PSEUDO SCALER 86 - MENU")
    {
        title_ = std::move(title);
        items_ = std::move(items);
        open_ = true;
        if (new_page) sel_ = 1;
        sel_ = std::clamp(sel_, 0, int(items_.size()) - 1);
    }
    void close() { open_ = false; }
    void select(int i) { sel_ = std::clamp(i, 0, std::max(0, int(items_.size()) - 1)); }
    size_t size() const { return items_.size(); }

    void up() { sel_ = (sel_ + int(items_.size()) - 1) % int(items_.size()); }
    void down() { sel_ = (sel_ + 1) % int(items_.size()); }
    void left() { change(-1); }
    void right() { change(+1); }
    void enter()
    {
        auto& it = items_[size_t(sel_)];
        if (it.activate) it.activate();
        else if (it.adjust) it.adjust(+1);
    }

    // Draw into one eye's rectangle (squeezed by xs / ys like the picture,
    // shifted by dx for the HUD's parallax).
    template <class P, class R>
    void draw(const P& r, const R& eye, float xs = 1.0f, float ys = 1.0f, float dx = 0.0f) const
    {
        if (!open_) return;
        const float H = float(eye.h) / ys;                  // unsqueezed eye height
        const float W = float(eye.w) / xs;
        float lines = float(items_.size()) + 1.5f; // items + title
        for (auto& it : items_) if (it.separator_before) lines += 0.35f;
        size_t longest = 0;
        for (auto& it : items_) longest = std::max(longest, it.label.size() + (it.value ? 14 : 0));
        // font pixel: fit the lines in 88 % of the height and the text in 80 % of the width
        // Font pixel: whole screen pixels (2 in half-width / half-height
        // eyes) so the text stays sharp. If the whole menu does not fit at
        // that size it scrolls with the selection instead of shrinking.
        const float step = crisp_px(0.0f, xs, ys);
        const float fit_h = H * 0.96f / (lines * 10.0f + 6.0f);
        const float fit_w = W * 0.9f / (6.0f * float(longest + 4));
        float px = std::max(step, std::round(fit_h / step) * step);
        px = std::min(px, std::max(step, std::floor(fit_w / step) * step));
        const float line_h = 10.0f * px;
        const int n = int(items_.size());
        int first = 0, count = n;
        float rows = lines;
        if (line_h * lines + 6.0f * px > H) {
            float seps = 0.0f;
            for (auto& it : items_) if (it.separator_before) seps += 0.35f;
            count = std::max(3, int((H - 6.0f * px) / line_h - 1.5f - seps)); // title + worst-case separators
            count = std::min(count, n);
            first = std::clamp(sel_ - count / 2, 0, n - count);
            rows = float(count) + 1.5f;
            for (int i = first + 1; i < first + count; ++i) if (items_[size_t(i)].separator_before) rows += 0.35f;
        }
        const float pw = 6.0f * px * float(longest + 4), ph = line_h * rows + 6.0f * px;
        const float x0 = (W - pw) * 0.5f, y0 = std::max(0.0f, (H - ph) * 0.5f);
        auto X = [&](float x) { return std::round(float(eye.x) + x * xs + dx); };
        auto Y = [&](float y) { return std::round(float(eye.y) + y * ys); };

        const FRect bg{X(x0), Y(y0), pw * xs, ph * ys};
        r.fill(bg, Rgba{8, 12, 30, 225});
        r.outline(bg, Rgba{90, 120, 200, 255});

        float y = y0 + 3.0f * px;
        draw_text(r, X(x0 + 2.0f * 6.0f * px), Y(y), px, xs, ys, count < n ? title_ + "  (" + std::to_string(sel_ + 1) + "/" + std::to_string(n) + ")" : title_,
                  Rgba{255, 230, 90, 255});
        y += line_h * 1.5f;
        for (size_t i = size_t(first); i < size_t(first + count); ++i) {
            const auto& it = items_[i];
            if (it.separator_before && int(i) != first) y += line_h * 0.35f;
            const bool on = int(i) == sel_;
            if (on) {
                r.fill(FRect{X(x0 + 2.0f * px), Y(y - 1.5f * px), (pw - 4.0f * px) * xs, line_h * ys}, Rgba{40, 70, 150, 255});
            }
            const Rgba c = on ? Rgba{255, 255, 255, 255} : Rgba{170, 180, 210, 255};
            draw_text(r, X(x0 + 2.0f * 6.0f * px), Y(y), px, xs, ys, it.label, c);
            if (it.value) {
                const std::string v = on ? "< " + it.value() + " >" : it.value();
                draw_text(r, X(x0 + pw - 2.0f * 6.0f * px - text_width(v, px)), Y(y), px, xs, ys, v,
                          on ? Rgba{255, 230, 90, 255} : Rgba{220, 200, 120, 255});
            }
            y += line_h;
        }
    }

private:
    void change(int d)
    {
        auto& it = items_[size_t(sel_)];
        if (it.adjust) it.adjust(d);
    }
    std::vector<MenuItem> items_;
    std::string title_ = "PSEUDO SCALER 86 - MENU";
    int sel_ = 0;
    bool open_ = false;
};

} // namespace vp
