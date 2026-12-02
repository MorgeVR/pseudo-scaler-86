// Pseudo Scaler 86 - Sega System 32 video, after MAME's segas32_v.cpp
// (Aaron Giles, BSD-3): two zooming tilemaps (NBG0/1), two row scroll /
// row select tilemaps (NBG2/3), the text layer, the bitmap layer, the
// line background colour, the sprite engine with its double-buffered
// frame buffers, and the mixer with priorities, blending and shadows.
//
// Layers are rendered at native resolution. For stereo the sprite list is
// drawn once per eye with each sprite moved by its own parallax, and the
// mixer reads every layer line through a per-eye horizontal shift.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "core/state.h"

namespace vp::sega {

struct S32Rect {
    int min_x = 0, max_x = -1, min_y = 0, max_y = -1;
    S32Rect() = default;
    S32Rect(int x0, int x1, int y0, int y1) : min_x(x0), max_x(x1), min_y(y0), max_y(y1) {}
    void set(int x0, int x1, int y0, int y1) { min_x = x0; max_x = x1; min_y = y0; max_y = y1; }
    bool contains_x(int x) const { return x >= min_x && x <= max_x; }
    bool contains_y(int y) const { return y >= min_y && y <= max_y; }
    S32Rect& operator&=(const S32Rect& o)
    {
        if (min_x < o.min_x) min_x = o.min_x;
        if (min_y < o.min_y) min_y = o.min_y;
        if (max_x > o.max_x) max_x = o.max_x;
        if (max_y > o.max_y) max_y = o.max_y;
        return *this;
    }
};

class S32Video {
public:
    static constexpr int W = 416, H = 224;
    enum Layer { TEXT = 0, NBG0, NBG1, NBG2, NBG3, BITMAP, SPRITES, BACKGROUND, NUM_LAYERS };

    void attach(const std::vector<uint8_t>* tiles, const std::vector<uint8_t>* sprites);
    void reset();

    // CPU side
    uint16_t videoram_r(int off) const { return vram_[size_t(off) & 0xffff]; }
    void videoram_w(int off, uint16_t v, uint16_t mask);
    uint16_t spriteram_r(int off) const { return sram_[size_t(off) & 0xffff]; }
    void spriteram_w(int off, uint16_t v, uint16_t mask);
    uint8_t sprite_control_r(int off) const;
    void sprite_control_w(int off, uint8_t v) { sprctl_[off & 7] = v; }
    uint16_t palette_r(int off) const;
    void palette_w(int off, uint16_t v, uint16_t mask);
    uint16_t mixer_r(int off) const { return mixer_[size_t(off) & 0x3f]; }
    void mixer_w(int off, uint16_t v, uint16_t mask) { uint16_t& r = mixer_[size_t(off) & 0x3f]; r = uint16_t((r & ~mask) | (v & mask)); }
    void set_tilebank_external(uint8_t v) { tilebank_ext_ = v; }
    void set_display_enable(bool on) { display_enable_ = on; }

    // end of VBLANK (+50 us in MAME): automatic sprite list processing
    void update_sprites();

    // per-frame rendering ------------------------------------------------
    // Called at the end of the visible area: latch the state for display.
    void latch_frame();
    bool display_enabled() const { return snap_.display_enable; }
    int screen_width() const { return (snap_.vram[0x1ff00 / 2] & 0x8000) ? 416 : 320; }

    // inverse depth for a sprite (from its list entry); set by the game
    // returns the sprite's horizontal shift, or PER_LINE to take it from
    // the per-line table (ground-plane sprites such as road strips)
    static constexpr int PER_LINE = -1000000;
    using SpriteDepthFn = std::function<int(const uint16_t* data)>;
    // Build the tilemap layers of the latched frame (once per frame).
    void build_layers();
    // Draw the latched sprite list for one eye: shift(data, ...) returns the
    // horizontal shift in pixels for each sprite.
    // (thread safe: draws into 'buf', W x H)
    void draw_sprites(const SpriteDepthFn& shift, const int* line_shift, std::vector<uint16_t>& buf) const;
    // Mix into 'out' (RGBA, W x H native pixels). layer_shift(layer, y)
    // gives each layer's horizontal shift on a line.
    void mix(uint32_t* out, int stride, const std::function<int(int layer, int y)>& layer_shift, const std::vector<uint16_t>& sprites) const;

    // accessors for depth analysis
    const uint16_t* latched_vram() const { return snap_.vram.data(); }
    const uint16_t* layer_line(int layer, int y) const { return layers_[size_t(layer)].data() + size_t(y) * W; }
    bool layer_line_transparent(int layer, int y) const { return transparent_[size_t(layer)][size_t(y)] != 0; }
    uint8_t enabled_layers() const { return enablemask_; }
    const uint16_t* latched_mixer() const { return snap_.mixer.data(); }
    struct SpriteInfo { int x, y, w, h; bool shadow; const uint16_t* data; int list_index; int group; S32Rect clip; };
    // walk the latched sprite list (positions after alignment / offsets)
    void list_sprites(std::vector<SpriteInfo>& out) const;

    void save(StateWriter& w) const;
    void load(StateReader& r);

private:
    struct Extents { uint8_t scan_extent[256]; uint16_t extent[256 + 32][16]; };
    struct Snap {
        std::array<uint16_t, 0x10000> vram{};
        std::array<uint16_t, 0x10000> sram{};
        std::array<uint16_t, 0x4000> pal{};
        std::array<uint16_t, 0x40> mixer{};
        std::array<uint8_t, 8> sprctl{};
        uint8_t tilebank_ext = 0;
        bool display_enable = false;
    };

    // CPU-visible state
    std::array<uint16_t, 0x10000> vram_{};
    std::array<uint16_t, 0x10000> sram_{};
    std::array<uint16_t, 0x4000> pal_{};
    std::array<uint16_t, 0x40> mixer_{};
    uint8_t sprctl_[8] = {}, sprctl_latched_[8] = {};
    uint8_t sprite_render_count_ = 0;
    uint8_t tilebank_ext_ = 0;
    bool display_enable_ = false;
    // sprite frame buffer state: the list that is on screen (copied at the
    // swap), and whether it was erased
    std::array<uint16_t, 0x10000> shown_sram_{};
    uint8_t shown_ctl_[8] = {};
    bool shown_valid_ = false;
    std::array<uint16_t, 0x10000> back_sram_{};
    uint8_t back_ctl_[8] = {};
    bool back_valid_ = false;
    int buffer_select_ = 0;

    // latched for display
    Snap snap_;
    std::array<uint16_t, 0x10000> snap_spr_{};
    uint8_t snap_spr_ctl_[8] = {};
    bool snap_spr_valid_ = false;

    const std::vector<uint8_t>* tiles_ = nullptr;
    const std::vector<uint8_t>* sprite_rom_ = nullptr;
    std::vector<uint32_t> sprite32_;            // sprite ROM as 32-bit words (MAME region32_be)

    // layer bitmaps
    std::array<std::vector<uint16_t>, NUM_LAYERS> layers_;
    std::array<std::array<uint8_t, 256>, NUM_LAYERS> transparent_{};
    uint8_t enablemask_ = 0;

    // helpers (MAME names)
    bool compute_clipping_extents(bool enable, bool clipout, int clipmask, const S32Rect& cliprect, Extents* list) const;
    void compute_tilemap_flips(int bgnum, bool& flipx, bool& flipy) const;
    uint16_t page_pixel(int page, int bank, int x, int y) const;
    void get_pages(int bgnum, int pages[4], int& bank) const;
    void update_tilemap_zoom(int layer, const S32Rect& cliprect, int bgnum);
    void update_tilemap_rowscroll(int layer, const S32Rect& cliprect, int bgnum);
    void update_tilemap_text(int layer, const S32Rect& cliprect);
    void update_bitmap(int layer, const S32Rect& cliprect);
    void update_background(int layer, const S32Rect& cliprect);
    int draw_one_sprite(uint16_t* bitmap, const uint16_t* data, const uint16_t* sram, const uint8_t* ctl, int xoffs, int yoffs, const S32Rect& clipin,
                        const S32Rect& clipout, int shift, const int* line_shift) const;
    void sprite_list(const uint16_t* sram, const uint8_t* ctl, const std::function<void(const uint16_t*, int, int, const S32Rect&, const S32Rect&, int&)>& fn, int* group = nullptr) const;
};

} // namespace vp::sega
