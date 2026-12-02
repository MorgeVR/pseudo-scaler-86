#include <functional>
#include <vector>
#include <cstdint>
#include <utility>
#include "machines/sega/s32_video.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace vp::sega {

static inline int sext(int v, int bits) { const int s = 32 - bits; return int(uint32_t(v) << s) >> s; }
static inline bool bit(int v, int n) { return (v >> n) & 1; }

static constexpr int LAYER_SPRITES_STORE = S32Video::SPRITES;

void S32Video::attach(const std::vector<uint8_t>* tiles, const std::vector<uint8_t>* sprites)
{
    tiles_ = tiles;
    sprite_rom_ = sprites;
    // MAME reads the sprite region as big-endian 32-bit words
    sprite32_.assign(sprites->size() / 4, 0);
    for (size_t i = 0; i < sprite32_.size(); ++i) {
        const uint8_t* p = sprites->data() + i * 4;
        sprite32_[i] = (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
    }
    for (auto& l : layers_) l.assign(size_t(W) * H, 0);
}

void S32Video::reset()
{
    vram_.fill(0);
    vram_[0x1ff00 / 2] = 0x8000;
    sram_.fill(0);
    pal_.fill(0);
    mixer_.fill(0xffff);
    std::memset(sprctl_, 0, sizeof sprctl_);
    std::memset(sprctl_latched_, 0, sizeof sprctl_latched_);
    sprite_render_count_ = 0;
    tilebank_ext_ = 0;
    display_enable_ = false;
    shown_sram_.fill(0);
    back_sram_.fill(0);
    std::memset(shown_ctl_, 0, sizeof shown_ctl_);
    std::memset(back_ctl_, 0, sizeof back_ctl_);
    shown_valid_ = back_valid_ = false;
    buffer_select_ = 0;
    snap_ = Snap{};
    snap_spr_valid_ = false;
}

void S32Video::videoram_w(int off, uint16_t v, uint16_t mask)
{
    uint16_t& r = vram_[size_t(off) & 0xffff];
    r = uint16_t((r & ~mask) | (v & mask));
}

void S32Video::spriteram_w(int off, uint16_t v, uint16_t mask)
{
    uint16_t& r = sram_[size_t(off) & 0xffff];
    r = uint16_t((r & ~mask) | (v & mask));
}

uint8_t S32Video::sprite_control_r(int off) const
{
    switch (off & 7) {
        case 0: return uint8_t(0xfc | (buffer_select_ ? 0 : 1));
        case 1: return 0xfc | 1;
        case 2: return uint8_t(0xfc | sprctl_latched_[2]);
        case 3: return uint8_t(0xfc | sprctl_latched_[3]);
        case 4: return uint8_t(0xfc | sprctl_latched_[4]);
        case 5: return uint8_t(0xfc | sprctl_latched_[5]);
        case 6: return uint8_t(0xfc | (sprctl_latched_[6] & 1));
        default: return 0xfc;
    }
}

static inline uint16_t to_bgr4(uint16_t value)
{
    const int r = (value >> 0) & 0x1f, g = (value >> 5) & 0x1f, b = (value >> 10) & 0x1f;
    value = uint16_t((value & 0x8000) | ((b & 0x01) << 14) | ((g & 0x01) << 13) | ((r & 0x01) << 12));
    value = uint16_t(value | ((b & 0x1e) << 7) | ((g & 0x1e) << 3) | ((r & 0x1e) >> 1));
    return value;
}
static inline uint16_t from_bgr4(uint16_t value)
{
    const int r = ((value >> 12) & 0x01) | ((value << 1) & 0x1e);
    const int g = ((value >> 13) & 0x01) | ((value >> 3) & 0x1e);
    const int b = ((value >> 14) & 0x01) | ((value >> 7) & 0x1e);
    return uint16_t((value & 0x8000) | (b << 10) | (g << 5) | (r << 0));
}

uint16_t S32Video::palette_r(int off) const
{
    const bool convert = bit(off, 14);
    off &= 0x3fff;
    return convert ? to_bgr4(pal_[size_t(off)]) : pal_[size_t(off)];
}

void S32Video::palette_w(int off, uint16_t data, uint16_t mask)
{
    const bool convert = bit(off, 14);
    off &= 0x3fff;
    auto wr = [&](int o) {
        uint16_t value = pal_[size_t(o)];
        if (convert) value = to_bgr4(value);
        value = uint16_t((value & ~mask) | (data & mask));
        if (convert) value = from_bgr4(value);
        pal_[size_t(o)] = value;
    };
    wr(off);
    // with blending enabled, writes go to both halves of palette RAM
    if (mixer_[0x4e / 2] & 0x0880) wr(off ^ 0x2000);
}

// MAME update_sprites (timer at the end of VBLANK)
void S32Video::update_sprites()
{
    if (!bit(sprctl_[3], 1)) {
        if (sprite_render_count_-- == 0) {
            sprctl_[0] = 3;
            sprite_render_count_ = sprctl_[3] & 1;
        }
    }
    if (bit(sprctl_[0], 1)) {
        // erase the visible buffer
        shown_valid_ = false;
    }
    if (bit(sprctl_[0], 0)) {
        // swap: the list drawn last time goes on screen; draw the new one
        shown_sram_ = back_sram_;
        std::memcpy(shown_ctl_, back_ctl_, sizeof shown_ctl_);
        shown_valid_ = back_valid_;
        buffer_select_ ^= 1;
        std::memcpy(sprctl_latched_, sprctl_, sizeof sprctl_latched_);
        back_sram_ = sram_;
        std::memcpy(back_ctl_, sprctl_latched_, sizeof back_ctl_);
        back_valid_ = true;
    }
    sprctl_[0] = 0;
}

void S32Video::latch_frame()
{
    snap_.vram = vram_;
    snap_.pal = pal_;
    snap_.mixer = mixer_;
    std::memcpy(snap_.sprctl.data(), sprctl_latched_, 8);
    snap_.tilebank_ext = tilebank_ext_;
    snap_.display_enable = display_enable_;
    snap_spr_ = shown_sram_;
    std::memcpy(snap_spr_ctl_, shown_ctl_, 8);
    snap_spr_valid_ = shown_valid_;
}

// ---------------------------------------------------------------------------
// Tilemaps
// ---------------------------------------------------------------------------
bool S32Video::compute_clipping_extents(bool enable, bool clipout, int clipmask, const S32Rect& cliprect, Extents* list) const
{
    const uint16_t* vr = snap_.vram.data();
    const bool flip = bit(vr[0x1ff00 / 2], 9);
    const bool perlineclip2 = bit(vr[0x1ff04 / 2], 4);
    const bool perlineclip3 = bit(vr[0x1ff04 / 2], 5);
    const int vis_r = screen_width() - 1, vis_b = H - 1;

    // MAME: the cliprect expanded to include the bottom-right
    S32Rect tempclip = cliprect;
    tempclip.max_x += 1;
    tempclip.max_y += 1;
    // MAME rectangle semantics for these "exclusive" rects: left/right stored as-is
    list->extent[0][0] = uint16_t(tempclip.min_x);
    list->extent[0][1] = uint16_t(tempclip.max_x);

    if (!enable) {
        std::memset(&list->scan_extent[tempclip.min_y], 0, size_t(tempclip.max_y - tempclip.min_y));
        return true;
    }

    S32Rect clips[5];
    int sorted[5];
    for (int i = 0; i < 5; i++) {
        if (!flip) {
            clips[i].set(vr[0x1ff60 / 2 + i * 4] & 0x1ff, (vr[0x1ff64 / 2 + i * 4] & 0x1ff) + 1, vr[0x1ff62 / 2 + i * 4] & 0x0ff,
                         (vr[0x1ff66 / 2 + i * 4] & 0x0ff) + 1);
        } else {
            clips[i].set((vis_r + 1) - ((vr[0x1ff64 / 2 + i * 4] & 0x1ff) + 1), (vis_r + 1) - (vr[0x1ff60 / 2 + i * 4] & 0x1ff),
                         (vis_b + 1) - ((vr[0x1ff66 / 2 + i * 4] & 0x0ff) + 1), (vis_b + 1) - (vr[0x1ff62 / 2 + i * 4] & 0x0ff));
        }
        clips[i] &= tempclip;
        sorted[i] = i;
    }
    for (int i = 1; i < 5; i++) {
        int j = i - 1;
        const int key = sorted[i];
        while (j >= 0 && clips[sorted[j]].min_x > clips[key].min_x) { sorted[j + 1] = sorted[j]; j--; }
        sorted[j + 1] = key;
    }
    for (int i = 1; i < 32; i++) {
        if (i & clipmask) {
            uint16_t* extent = &list->extent[i][0];
            uint16_t* const first = extent + 1;
            *extent++ = uint16_t(tempclip.min_x);
            for (int j = 0; j < 5; j++) {
                if (bit(i, sorted[j])) {
                    const S32Rect& cur = clips[sorted[j]];
                    if (extent != first && cur.min_x <= extent[-1]) {
                        if (cur.max_x > extent[-1]) extent[-1] = uint16_t(cur.max_x);
                    } else {
                        *extent++ = uint16_t(cur.min_x);
                        *extent++ = uint16_t(cur.max_x);
                    }
                }
            }
            *extent++ = uint16_t(tempclip.max_x);
        }
    }
    for (int y = tempclip.min_y; y < tempclip.max_y; y++) {
        int sect = 0;
        for (int i = 0; i < 5; i++)
            if (bit(clipmask, i) && y >= clips[i].min_y && y < clips[i].max_y) sect |= 1 << i;
        if (perlineclip2 || perlineclip3) {
            S32Rect lineclips[5];
            int linesorted[5];
            const int line = flip ? (vis_b - y) : y;
            const uint16_t* table = &vr[size_t((vr[0x1ff04 / 2] >> 10) * 0x400) & 0xffff];
            for (int i = 0; i < 5; i++) { lineclips[i] = clips[i]; linesorted[i] = i; }
            auto perline = [&](int w, int base_min, int base_max) {
                const uint16_t minx = table[base_min + line], maxx = table[base_max + line];
                if (minx == 0xffff || maxx == 0xffff) { sect &= ~(1 << w); return; }
                if (!flip) { lineclips[w].min_x = minx & 0x1ff; lineclips[w].max_x = (maxx & 0x1ff) + 1; }
                else { lineclips[w].min_x = (vis_r + 1) - ((maxx & 0x1ff) + 1); lineclips[w].max_x = (vis_r + 1) - (minx & 0x1ff); }
                lineclips[w] &= tempclip;
                if (lineclips[w].min_x >= lineclips[w].max_x) sect &= ~(1 << w);
            };
            if (perlineclip2 && bit(clipmask, 2)) perline(2, 0x000, 0x200);
            if (perlineclip3 && bit(clipmask, 3)) perline(3, 0x100, 0x300);
            for (int i = 1; i < 5; i++) {
                int j = i - 1;
                const int key = linesorted[i];
                while (j >= 0 && lineclips[linesorted[j]].min_x > lineclips[key].min_x) { linesorted[j + 1] = linesorted[j]; j--; }
                linesorted[j + 1] = key;
            }
            uint16_t* extent = &list->extent[32 + y][0];
            uint16_t* const first = extent + 1;
            *extent++ = uint16_t(tempclip.min_x);
            for (int j = 0; j < 5; j++) {
                if (bit(sect, linesorted[j])) {
                    const S32Rect& cur = lineclips[linesorted[j]];
                    if (extent != first && cur.min_x <= extent[-1]) {
                        if (cur.max_x > extent[-1]) extent[-1] = uint16_t(cur.max_x);
                    } else {
                        *extent++ = uint16_t(cur.min_x);
                        *extent++ = uint16_t(cur.max_x);
                    }
                }
            }
            *extent++ = uint16_t(tempclip.max_x);
            list->scan_extent[y] = uint8_t(32 + y); // (fits: y < 224)
        } else {
            list->scan_extent[y] = uint8_t(sect);
        }
    }
    return clipout;
}

void S32Video::compute_tilemap_flips(int bgnum, bool& flipx, bool& flipy) const
{
    const uint16_t c = snap_.vram[0x1ff00 / 2];
    const bool global_flip = bit(c, 9), layer_flip = bit(c, bgnum), prohibit_flipy = bit(c, 8);
    flipx = layer_flip ? !global_flip : global_flip;
    flipy = (layer_flip && !prohibit_flipy) ? !global_flip : global_flip;
}

// one pixel of a 512x256 tilemap page (32x16 tiles of 16x16): colour * 16 + pen
uint16_t S32Video::page_pixel(int page, int bank, int x, int y) const
{
    const uint16_t data = snap_.vram[size_t(((page & 0x7f) << 9) | ((y >> 4) << 5) | (x >> 4))];
    const uint32_t code = uint32_t((bank << 13) | (data & 0x1fff));
    const int color = (data >> 4) & 0x1ff;
    int px = x & 15, py = y & 15;
    if (data & 0x4000) px = 15 - px;   // TILE_FLIPX (bit 14)
    if (data & 0x8000) py = 15 - py;   // TILE_FLIPY (bit 15)
    static const int xo[16] = {0, 4, 16, 20, 8, 12, 24, 28, 32, 36, 48, 52, 40, 44, 56, 60};
    const size_t ntiles = tiles_->size() / 128;
    const size_t t = ntiles ? code % ntiles : 0;
    const int bitoff = xo[px];
    const uint8_t b = (*tiles_)[t * 128 + size_t(py) * 8 + size_t(bitoff >> 3)];
    const int pix = (bitoff & 4) ? (b & 15) : (b >> 4);
    return uint16_t(color * 16 + pix);
}

void S32Video::get_pages(int bgnum, int pages[4], int& bank) const
{
    const uint16_t* vr = snap_.vram.data();
    bank = ((snap_.tilebank_ext & 1) << 1) | ((vr[0x1ff00 / 2] & 0x400) >> 10);
    pages[0] = (vr[0x1ff40 / 2 + 2 * bgnum + 0] >> 0) & 0x7f;
    pages[1] = (vr[0x1ff40 / 2 + 2 * bgnum + 0] >> 8) & 0x7f;
    pages[2] = (vr[0x1ff40 / 2 + 2 * bgnum + 1] >> 0) & 0x7f;
    pages[3] = (vr[0x1ff40 / 2 + 2 * bgnum + 1] >> 8) & 0x7f;
}

void S32Video::update_tilemap_zoom(int layer, const S32Rect& cliprect, int bgnum)
{
    const uint16_t* vr = snap_.vram.data();
    uint16_t* bitmap = layers_[size_t(layer)].data();
    int pages[4], bank;
    get_pages(bgnum, pages, bank);
    bool flipx, flipy;
    compute_tilemap_flips(bgnum, flipx, flipy);
    const bool clipenable = bit(vr[0x1ff02 / 2], 11 + bgnum);
    const bool clipout = bit(vr[0x1ff02 / 2], 6 + bgnum);
    const int clips = (vr[0x1ff06 / 2] >> (4 * bgnum)) & 0x0f;
    static Extents ext;
    const bool clipdraw_start = compute_clipping_extents(clipenable, clipout, clips, cliprect, &ext);

    int dstxstep = vr[0x1ff50 / 2 + 2 * bgnum] & 0xfff;
    int dstystep = bit(vr[0x1ff00 / 2], 14) ? (vr[0x1ff52 / 2 + 2 * bgnum] & 0xfff) : dstxstep;
    if (dstxstep < 0x80) dstxstep = 0x80;
    if (dstystep < 0x80) dstystep = 0x80;
    uint32_t srcxstep = (0x200u << 20) / uint32_t(dstxstep);
    uint32_t srcystep = (0x200u << 20) / uint32_t(dstystep);
    uint32_t srcx_start = uint32_t(vr[0x1ff12 / 2 + 4 * bgnum] & 0x3ff) << 20;
    srcx_start += uint32_t(vr[0x1ff10 / 2 + 4 * bgnum] & 0xff00) << 4;
    uint32_t srcy = uint32_t(vr[0x1ff16 / 2 + 4 * bgnum] & 0x1ff) << 20;
    srcy += uint32_t(vr[0x1ff14 / 2 + 4 * bgnum] & 0xfe00) << 4;
    srcx_start -= uint32_t(sext(vr[0x1ff30 / 2 + 2 * bgnum], (dstxstep != 0x200) ? 10 : 9)) * srcxstep;
    srcy -= uint32_t(sext(vr[0x1ff32 / 2 + 2 * bgnum], (dstystep != 0x200) ? 10 : 9)) * srcystep;
    srcx_start += uint32_t(cliprect.min_x) * srcxstep;
    srcy += uint32_t(cliprect.min_y) * srcystep;
    const int vis_r = screen_width() - 1, vis_b = H - 1;
    if (flipy) { srcy += uint32_t(vis_b - 2 * cliprect.min_y) * srcystep; srcystep = uint32_t(-int32_t(srcystep)); }
    if (flipx) { srcx_start += uint32_t(vis_r - 2 * cliprect.min_x) * srcxstep; srcxstep = uint32_t(-int32_t(srcxstep)); }

    const int width = cliprect.max_x - cliprect.min_x + 1;
    for (int y = cliprect.min_y; y <= cliprect.max_y; y++) {
        const uint16_t* extents = &ext.extent[ext.scan_extent[y]][0];
        uint16_t* const dst = bitmap + size_t(y) * W;
        bool clipdraw = clipdraw_start;
        if (clipdraw || extents[1] <= cliprect.max_x) {
            int transparent = 0;
            const int half = int((srcy >> 27) & 2);
            const int row = int((srcy >> 20) & 0xff);
            uint32_t srcx = srcx_start;
            while (true) {
                if (clipdraw) {
                    for (int x = extents[0]; x < extents[1]; x++) {
                        const int page = pages[half + int((srcx >> 29) & 1)];
                        uint16_t pix = page_pixel(page, bank, int((srcx >> 20) & 0x1ff), row);
                        srcx += srcxstep;
                        if ((pix & 0x0f) == 0) pix = 0, transparent++;
                        dst[x] = pix;
                    }
                } else {
                    const int pixels = extents[1] - extents[0];
                    std::fill_n(&dst[extents[0]], pixels, uint16_t(0));
                    srcx += srcxstep * uint32_t(pixels);
                    transparent += pixels;
                }
                if (extents[1] > cliprect.max_x) break;
                clipdraw = !clipdraw;
                extents++;
            }
            transparent_[size_t(layer)][size_t(y)] = transparent == width;
        } else {
            transparent_[size_t(layer)][size_t(y)] = 1;
        }
        srcy += srcystep;
    }
}

void S32Video::update_tilemap_rowscroll(int layer, const S32Rect& cliprect, int bgnum)
{
    const uint16_t* vr = snap_.vram.data();
    uint16_t* bitmap = layers_[size_t(layer)].data();
    int pages[4], bank;
    get_pages(bgnum, pages, bank);
    bool flipx, flipy;
    compute_tilemap_flips(bgnum, flipx, flipy);
    const bool clipenable = bit(vr[0x1ff02 / 2], 11 + bgnum);
    const bool clipout = bit(vr[0x1ff02 / 2], 6 + bgnum);
    const int clips = (vr[0x1ff06 / 2] >> (4 * bgnum)) & 0x0f;
    static Extents ext;
    const bool clipdraw_start = compute_clipping_extents(clipenable, clipout, clips, cliprect, &ext);

    bool rowscroll = bit(vr[0x1ff04 / 2], bgnum - 2);
    bool rowselect = bit(vr[0x1ff04 / 2], bgnum);
    if (bit(vr[0x1ff04 / 2], bgnum + 2)) rowscroll = rowselect = false;
    const uint16_t* table = &vr[size_t((vr[0x1ff04 / 2] >> 10) * 0x400) & 0xffff];
    const int xscroll = (vr[0x1ff12 / 2 + 4 * bgnum] & 0x3ff) - (vr[0x1ff30 / 2 + 2 * bgnum] & 0x1ff);
    const int yscroll = vr[0x1ff16 / 2 + 4 * bgnum] & 0x1ff;
    const int vis_b = H - 1;
    const int width = cliprect.max_x - cliprect.min_x + 1;

    for (int y = cliprect.min_y; y <= cliprect.max_y; y++) {
        const uint16_t* extents = &ext.extent[ext.scan_extent[y]][0];
        uint16_t* const dst = bitmap + size_t(y) * W;
        bool clipdraw = clipdraw_start;
        if (clipdraw || extents[1] <= cliprect.max_x) {
            int transparent = 0;
            int srcx, srcxstep;
            if (!flipx) { srcx = cliprect.min_x + xscroll; srcxstep = 1; }
            else { srcx = cliprect.max_x + xscroll; srcxstep = -1; }
            int srcy, ylookup;
            if (!flipy) { srcy = yscroll + y; ylookup = y; }
            else { srcy = yscroll + vis_b - y; ylookup = vis_b - y; }
            if (rowscroll) srcx += table[0x000 + 0x100 * (bgnum - 2) + ylookup] & 0x3ff;
            if (rowselect) srcy = (yscroll + table[0x200 + 0x100 * (bgnum - 2) + ylookup]) & 0x1ff;
            const int half = (srcy >> 7) & 2;
            const int row = srcy & 0xff;
            while (true) {
                if (clipdraw) {
                    for (int x = extents[0]; x < extents[1]; x++, srcx += srcxstep) {
                        const int page = pages[half + ((srcx >> 9) & 1)];
                        uint16_t pix = page_pixel(page, bank, srcx & 0x1ff, row);
                        if ((pix & 0x0f) == 0) pix = 0, transparent++;
                        dst[x] = pix;
                    }
                } else {
                    const int pixels = extents[1] - extents[0];
                    std::fill_n(&dst[extents[0]], pixels, uint16_t(0));
                    srcx += srcxstep * pixels;
                    transparent += pixels;
                }
                if (extents[1] > cliprect.max_x) break;
                clipdraw = !clipdraw;
                extents++;
            }
            transparent_[size_t(layer)][size_t(y)] = transparent == width;
        } else {
            transparent_[size_t(layer)][size_t(y)] = 1;
        }
    }
}

void S32Video::update_tilemap_text(int layer, const S32Rect& cliprect)
{
    const uint16_t* vr = snap_.vram.data();
    uint16_t* bitmap = layers_[size_t(layer)].data();
    const bool flip = bit(vr[0x1ff00 / 2], 9);
    const int page = ((vr[0x1ff5c / 2] >> 4) & 0x1f) << 11;
    const int tbank = (vr[0x1ff5c / 2] & 7) << 9;
    const int vis_r = screen_width() - 1, vis_b = H - 1;
    for (int y = cliprect.min_y; y <= cliprect.max_y; y++) {
        uint16_t* dst = bitmap + size_t(y) * W;
        int any = 0;
        for (int x = cliprect.min_x; x <= cliprect.max_x; x++) {
            // tilemap 512x256, flipped as a whole when the screen is flipped
            const int tx = flip ? ((vis_r - x) & 511) : x, ty = flip ? ((vis_b - y) & 255) : y;
            const uint16_t data = vr[size_t(page | ((ty >> 3) << 6) | (tx >> 3)) & 0xffff];
            const int code = (tbank | (data & 0x1ff)) & 0xfff;
            const int color = (data >> 9) & 0x7f;
            // 8x8x4 packed, MSB first, from video RAM (little-endian words)
            const size_t byteoff = size_t(code) * 32 + size_t(ty & 7) * 4 + size_t((tx & 7) >> 1);
            const uint16_t w = vr[(byteoff >> 1) & 0xffff];
            const uint8_t b = (byteoff & 1) ? uint8_t(w >> 8) : uint8_t(w);
            const int pix = (tx & 1) ? (b & 15) : (b >> 4);
            dst[x] = pix ? uint16_t(color * 16 + pix) : 0;
            any |= pix;
        }
        transparent_[size_t(layer)][size_t(y)] = !any;
    }
}

void S32Video::update_bitmap(int layer, const S32Rect& cliprect)
{
    const uint16_t* vr = snap_.vram.data();
    uint16_t* bitmap = layers_[size_t(layer)].data();
    const int bpp = bit(vr[0x1ff00 / 2], 11) ? 8 : 4;
    const bool clipenable = bit(vr[0x1ff02 / 2], 15);
    const bool clipout = bit(vr[0x1ff02 / 2], 10);
    static Extents ext;
    const bool clipdraw_start = compute_clipping_extents(clipenable, clipout, 0x10, cliprect, &ext);
    const int xscroll = vr[0x1ff88 / 2] & 0x1ff;
    const int yscroll = vr[0x1ff8a / 2] & 0x1ff;
    const int color = (vr[0x1ff8c / 2] << 4) & 0x1fff0 & ~((1 << bpp) - 1);
    const int width = cliprect.max_x - cliprect.min_x + 1;
    for (int y = cliprect.min_y; y <= cliprect.max_y; y++) {
        const uint16_t* extents = &ext.extent[ext.scan_extent[y]][0];
        uint16_t* const dst = bitmap + size_t(y) * W;
        bool clipdraw = clipdraw_start;
        if (clipdraw || extents[1] <= cliprect.max_x) {
            int transparent = 0;
            while (true) {
                if (clipdraw) {
                    if (bpp == 8) {
                        const size_t base = size_t(512 / 2 * ((y + yscroll) & 0xff)) * 2;
                        for (int x = extents[0]; x < extents[1]; x++) {
                            const int effx = (x + xscroll) & 0x1ff;
                            const size_t bo = base + size_t(effx);
                            const uint16_t w = vr[(bo >> 1) & 0xffff];
                            int pix = ((bo & 1) ? (w >> 8) : (w & 0xff)) + color;
                            if ((pix & 0xff) == 0) pix = 0, transparent++;
                            dst[x] = uint16_t(pix);
                        }
                    } else {
                        const uint16_t* src = &vr[size_t(512 / 4 * ((y + yscroll) & 0x1ff))];
                        for (int x = extents[0]; x < extents[1]; x++) {
                            const int effx = (x + xscroll) & 0x1ff;
                            int pix = ((src[effx / 4] >> (4 * (effx & 3))) & 0x0f) + color;
                            if ((pix & 0x0f) == 0) pix = 0, transparent++;
                            dst[x] = uint16_t(pix);
                        }
                    }
                } else {
                    const int pixels = extents[1] - extents[0];
                    std::fill_n(&dst[extents[0]], pixels, uint16_t(0));
                    transparent += pixels;
                }
                if (extents[1] > cliprect.max_x) break;
                clipdraw = !clipdraw;
                extents++;
            }
            transparent_[size_t(layer)][size_t(y)] = transparent == width;
        } else {
            transparent_[size_t(layer)][size_t(y)] = 1;
        }
    }
}

void S32Video::update_background(int layer, const S32Rect& cliprect)
{
    const uint16_t* vr = snap_.vram.data();
    uint16_t* bitmap = layers_[size_t(layer)].data();
    const bool flip = bit(vr[0x1ff00 / 2], 9);
    for (int y = cliprect.min_y; y <= cliprect.max_y; y++) {
        uint16_t* const dst = bitmap + size_t(flip ? (cliprect.max_y - y) : y) * W;
        int color;
        if (bit(vr[0x1ff5e / 2], 15)) {
            const int yoffset = (vr[0x1ff5e / 2] + y) & 0x1ff;
            color = (vr[0x1ff5e / 2] & 0x1e00) + yoffset;
        } else {
            color = vr[0x1ff5e / 2] & 0x1e00;
        }
        for (int x = cliprect.min_x; x <= cliprect.max_x; x++) dst[x] = uint16_t(color);
        transparent_[size_t(layer)][size_t(y)] = 0;
    }
}

void S32Video::build_layers()
{
    const uint16_t* vr = snap_.vram.data();
    const S32Rect clip(0, screen_width() - 1, 0, H - 1);
    const int enable0 = !bit(vr[0x1ff02 / 2], 0) && !bit(vr[0x1ff8e / 2], 1);
    const int enable1 = !bit(vr[0x1ff02 / 2], 1) && !bit(vr[0x1ff8e / 2], 2);
    const int enable2 = !bit(vr[0x1ff02 / 2], 2) && !bit(vr[0x1ff8e / 2], 3) && !bit(vr[0x1ff00 / 2], 12);
    const int enable3 = !bit(vr[0x1ff02 / 2], 3) && !bit(vr[0x1ff8e / 2], 4) && !bit(vr[0x1ff00 / 2], 13);
    const int enablet = !bit(vr[0x1ff02 / 2], 4) && !bit(vr[0x1ff8e / 2], 0);
    const int enableb = !bit(vr[0x1ff02 / 2], 5) && !bit(vr[0x1ff8e / 2], 5);
    if (enable0) update_tilemap_zoom(NBG0, clip, 0);
    if (enable1) update_tilemap_zoom(NBG1, clip, 1);
    if (enable2) update_tilemap_rowscroll(NBG2, clip, 2);
    if (enable3) update_tilemap_rowscroll(NBG3, clip, 3);
    if (enablet) update_tilemap_text(TEXT, clip);
    if (enableb) update_bitmap(BITMAP, clip);
    update_background(BACKGROUND, clip);
    enablemask_ = uint8_t((enablet << 0) | (enable0 << 1) | (enable1 << 2) | (enable2 << 3) | (enable3 << 4) | (enableb << 5));
}

// ---------------------------------------------------------------------------
// Sprites (MAME draw_one_sprite / sprite_render_list)
// ---------------------------------------------------------------------------
int S32Video::draw_one_sprite(uint16_t* bitmap, const uint16_t* data, const uint16_t* sram, const uint8_t* ctl, int xoffs, int yoffs, const S32Rect& clipin,
                              const S32Rect& clipout, int shift, const int* line_shift) const
{
    static const int transparency_masks[4][4] = {
        {0x7fff, 0x3fff, 0x1fff, 0x0fff}, {0x3fff, 0x1fff, 0x0fff, 0x07ff}, {0x3fff, 0x1fff, 0x0fff, 0x07ff}, {0x1fff, 0x0fff, 0x07ff, 0x03ff}};
    const int numbanks = int(sprite32_.size() >> 20);   // banks of 1M 32-bit words (MAME)
    const bool indirect = bit(data[0], 13), indlocal = bit(data[0], 12);
    const bool shadow = bit(data[0], 11) && bit(ctl[0x0a / 2], 0);
    const bool fromram = bit(data[0], 10), bpp8 = bit(data[0], 9);
    const int transp = bit(data[0], 8) ? 0 : (bpp8 ? 0xff : 0x0f);
    const bool flipy = bit(data[0], 7), flipx = bit(data[0], 6);
    const bool offsety = bit(data[0], 5), offsetx = bit(data[0], 4);
    const int adjusty = (data[0] >> 2) & 3, adjustx = (data[0] >> 0) & 3;
    const int srch = data[1] >> 8;
    const int srcw = bpp8 ? (data[1] & 0x3f) : ((data[1] >> 1) & 0x3f);
    int bank = ((data[3] & 0x0800) >> 11) | ((data[3] & 0x4000) >> 13);
    const int dsth = data[2] & 0x3ff, dstw = data[3] & 0x3ff;
    const bool per_line = shift == PER_LINE && line_shift;
    if (shift == PER_LINE) shift = 0;
    int ypos = sext(data[4], 12), xpos = sext(data[5], 12);
    uint32_t addr = uint32_t(data[6] | ((data[2] & 0xf000) << 4));
    const int color = 0x8000 | (data[7] & (bpp8 ? 0x7f00 : 0x7ff0));
    int xdelta = 1, ydelta = 1, yacc = 0;
    uint16_t indtable[16] = {};
    const uint32_t* spritedata;
    uint32_t addrmask;
    static thread_local std::vector<uint32_t> ram32;

    if (srcw == 0 || srch == 0 || dstw == 0 || dsth == 0) return (indirect && indlocal) ? 2 : 0;
    int transmask = transparency_masks[ctl[0x08 / 2] & 3][ctl[0x0a / 2] & 3];
    if (bpp8) transmask &= 0xfff0;
    if (indirect) {
        const uint16_t* src = indlocal ? &data[8] : &sram[size_t(8 * (data[7] & 0x1fff))];
        for (int x = 0; x < 16; x++) indtable[x] = uint16_t((src[x] & (bpp8 ? 0xfff0 : 0xffff)) | (bit(ctl[0x0a / 2], 0) ? 0x8000 : 0));
    }
    if (fromram) {
        ram32.resize(0x8000);
        for (size_t i = 0; i < 0x8000; ++i) {
            const uint16_t a = sram[i * 2], b = sram[i * 2 + 1];
            ram32[i] = uint32_t(((b >> 8) & 0xff) | ((b << 8) & 0xff00) | ((uint32_t(a) << 8) & 0xff0000) | ((uint32_t(a) << 24) & 0xff000000));
        }
        spritedata = ram32.data();
        addrmask = 0x7fff;
    } else {
        if (numbanks) bank %= numbanks;
        else return (indirect && indlocal) ? 2 : 0;
        spritedata = sprite32_.data() + (size_t(bank) << 20);
        addrmask = 0xfffff;
    }
    const int hzoom = (((bpp8 ? 4 : 8) * srcw) << 16) / dstw;
    const int vzoom = (srch << 16) / dsth;
    if (offsetx) xpos += xoffs;
    switch (adjustx) { case 0: case 3: xpos -= (dstw - 1) / 2; break; case 1: xpos -= dstw - 1; break; default: break; }
    if (offsety) ypos += yoffs;
    switch (adjusty) { case 0: case 3: ypos -= (dsth - 1) / 2; break; case 1: ypos -= dsth - 1; break; default: break; }
    if (flipx) { xpos += dstw - 1; xdelta = -1; }
    if (flipy) { ypos += dsth - 1; ydelta = -1; }
    const int xtarget0 = xpos + xdelta * dstw;
    const int ytarget = ypos + ydelta * dsth;
    const int xpos0 = xpos;
    for (int y = ypos; y != ytarget; y += ydelta) {
        // this row's horizontal shift (per-sprite, or per line)
        const int rs = per_line ? line_shift[std::clamp(y, 0, H - 1)] : shift;
        xpos = xpos0 + rs;
        int xtarget = xtarget0 + rs;
        bool row_ok = true;
        if (xdelta > 0 && xtarget > clipin.max_x) { xtarget = clipin.max_x + 1; if (xpos >= xtarget) row_ok = false; }
        if (xdelta < 0 && xtarget < clipin.min_x) { xtarget = clipin.min_x - 1; if (xpos <= xtarget) row_ok = false; }
        if (row_ok && y >= clipin.min_y && y <= clipin.max_y && y >= 0 && y < H) {
            const bool do_clipout = clipout.contains_y(y);
            uint16_t* const dest = bitmap + size_t(y) * W;
            int xacc = 0;
            auto put = [&](int x, int pix, int trans, bool p8) {
                if (!clipin.contains_x(x) || (do_clipout && clipout.contains_x(x)) || pix == trans || x < 0 || x >= W) return;
                if (!indirect) {
                    if (pix != 0) {
                        if (!shadow) dest[x] = uint16_t(color | pix);
                        else dest[x] &= 0x7fff;
                    }
                } else {
                    const int indpix = p8 ? ((indtable[pix >> 4]) | (pix & 0x0f)) : indtable[pix];
                    if ((indpix & transmask) != transmask) {
                        if (!shadow) dest[x] = uint16_t(indpix);
                        else dest[x] &= 0x7fff;
                    }
                }
            };
            uint32_t curaddr = addr - 1;
            if (!bpp8) {
                for (int x = xpos; x != xtarget;) {
                    const uint32_t pixels = spritedata[++curaddr & addrmask];
                    int pix = 0;
                    for (int k = 0; k < 8; ++k) {
                        pix = int((pixels >> (28 - 4 * k)) & 0xf);
                        const int tr = (k == 0 || k == 7) ? transp : 0;
                        while (xacc < 0x10000 && x != xtarget) { put(x, pix, tr, false); x += xdelta; xacc += hzoom; }
                        xacc -= 0x10000;
                    }
                    if (transp != 0 && pix == 0x0f) break;
                }
            } else {
                for (int x = xpos; x != xtarget;) {
                    const uint32_t pixels = spritedata[++curaddr & addrmask];
                    int pix = 0;
                    for (int k = 0; k < 4; ++k) {
                        pix = int((pixels >> (24 - 8 * k)) & 0xff);
                        const int tr = (k == 0 || k == 3) ? transp : 0;
                        while (xacc < 0x10000 && x != xtarget) { put(x, pix, tr, true); x += xdelta; xacc += hzoom; }
                        xacc -= 0x10000;
                    }
                    if (transp != 0 && pix == 0xff) break;
                }
            }
        }
        yacc += vzoom;
        addr += uint32_t(srcw * (yacc >> 16));
        yacc &= 0xffff;
    }
    return (indirect && indlocal) ? 2 : 0;
}

void S32Video::sprite_list(const uint16_t* sram, const uint8_t* ctl,
                           const std::function<void(const uint16_t*, int, int, const S32Rect&, const S32Rect&, int&)>& fn, int* group) const
{
    int xoffs = 0, yoffs = 0, numentries = 0, spritenum = 0;
    const S32Rect outerclip(0, bit(ctl[0x0c / 2], 0) ? 415 : 319, 0, 223);
    S32Rect clipin(outerclip), clipout(0, -1, 0, -1);
    while (numentries++ < 0x20000 / 16) {
        const uint16_t* const sprite = &sram[size_t(8 * (spritenum & 0x1fff))];
        switch (sprite[0] >> 14) {
            case 0: {
                int skip = 0;
                fn(sprite, xoffs, yoffs, clipin, clipout, skip);
                spritenum += 1 + skip;
                break;
            }
            case 1:
                if (group) ++*group;
                if (bit(sprite[0], 12)) {
                    clipin.set(sext(sprite[2], 12), sext(sprite[3], 12), sext(sprite[0], 12), sext(sprite[1], 12));
                    clipin &= outerclip;
                }
                if (bit(sprite[0], 13)) clipout.set(sext(sprite[6], 12), sext(sprite[7], 12), sext(sprite[4], 12), sext(sprite[5], 12));
                spritenum++;
                break;
            case 2:
                if (bit(sprite[0], 13)) { yoffs = sext(sprite[1], 12); xoffs = sext(sprite[2], 12); }
                spritenum = sprite[0] & 0x1fff;
                break;
            case 3:
                numentries = 0x20000 / 16;
                break;
        }
    }
}

void S32Video::draw_sprites(const SpriteDepthFn& shift, const int* line_shift, std::vector<uint16_t>& buf) const
{
    buf.assign(size_t(W) * H, uint16_t(0xffff));
    if (!snap_spr_valid_) return;
    const uint16_t* sram = snap_spr_.data();
    const uint8_t* ctl = snap_spr_ctl_;
    sprite_list(sram, ctl, [&](const uint16_t* d, int xo, int yo, const S32Rect& ci, const S32Rect& co, int& skip) {
        const int s = shift ? shift(d) : 0;
        skip = draw_one_sprite(buf.data(), d, sram, ctl, xo, yo, ci, co, s, line_shift);
    });
}

void S32Video::list_sprites(std::vector<SpriteInfo>& out) const
{
    out.clear();
    if (!snap_spr_valid_) return;
    int idx = 0, group = 0;
    sprite_list(snap_spr_.data(), snap_spr_ctl_, [&](const uint16_t* data, int xoffs, int yoffs, const S32Rect& clipin, const S32Rect&, int& skip) {
        skip = (bit(data[0], 13) && bit(data[0], 12)) ? 2 : 0;
        const int dsth = data[2] & 0x3ff, dstw = data[3] & 0x3ff;
        const int srch = data[1] >> 8;
        const int srcw = bit(data[0], 9) ? (data[1] & 0x3f) : ((data[1] >> 1) & 0x3f);
        if (!srcw || !srch || !dsth || !dstw) { idx++; return; }
        int ypos = sext(data[4], 12), xpos = sext(data[5], 12);
        if (bit(data[0], 4)) xpos += xoffs;
        switch (data[0] & 3) { case 0: case 3: xpos -= (dstw - 1) / 2; break; case 1: xpos -= dstw - 1; break; default: break; }
        if (bit(data[0], 5)) ypos += yoffs;
        switch ((data[0] >> 2) & 3) { case 0: case 3: ypos -= (dsth - 1) / 2; break; case 1: ypos -= dsth - 1; break; default: break; }
        out.push_back({xpos, ypos, dstw, dsth, bit(data[0], 11), data, idx++, group, clipin});
    }, &group);
}

// ---------------------------------------------------------------------------
// Mixer (MAME mix_all_layers, screen 0)
// ---------------------------------------------------------------------------
static inline uint8_t compute_color_offsets(const uint16_t* mixer, int layerbit, int layerflag)
{
    const int mode = ((mixer[0x3e / 2] & 0x8000) >> 14) | (layerbit & 1);
    switch (mode) {
        case 1: return 2;
        case 2: return (!layerflag) ? 2 : 0;
        default: return !layerflag;
    }
}

static inline uint16_t compute_sprite_blend(uint8_t encoding)
{
    const int value = encoding & 0xf;
    switch ((encoding >> 4) & 3) {
        case 0: return uint16_t(1 << value);
        case 1: return uint16_t((1 << value) | ((1 << value) - 1));
        case 2: return uint16_t(~((1 << value) - 1) & 0xffff);
        default: return 0xffff;
    }
}

void S32Video::mix(uint32_t* out, int stride, const std::function<int(int layer, int y)>& layer_shift, const std::vector<uint16_t>& sprites) const
{
    const uint16_t* mixer = snap_.mixer.data();
    const uint16_t* pal = snap_.pal.data();
    const int sw = screen_width();
    if (!snap_.display_enable) {
        for (int y = 0; y < H; ++y) std::fill_n(out + size_t(y) * stride, sw, 0xff000000u);
        return;
    }
    // debugging: VP_S32_ONLY=n shows one layer (6 = sprites)
    static const int only = [] { const char* e = std::getenv("VP_S32_ONLY"); return e ? std::atoi(e) : -1; }();
    const uint8_t enablemask = only >= 0 ? uint8_t(only < 6 ? (1 << only) : 0) : enablemask_;
    const bool show_sprites = only < 0 || only == SPRITES;
    const bool blendenable = bit(mixer[0x4e / 2], 11);
    const int blendfactor = (mixer[0x4e / 2] >> 8) & 7;
    struct Info { uint16_t palbase, sprblendmask; uint8_t blendmask, index, effpri, mixshift, coloroffs; };
    Info layerorder[16][8] = {}, layersort[8] = {};
    int rgboffs[3][3];
    rgboffs[0][0] = sext(mixer[0x40 / 2], 6); rgboffs[0][1] = sext(mixer[0x42 / 2], 6); rgboffs[0][2] = sext(mixer[0x44 / 2], 6);
    rgboffs[1][0] = sext(mixer[0x46 / 2], 6); rgboffs[1][1] = sext(mixer[0x48 / 2], 6); rgboffs[1][2] = sext(mixer[0x4a / 2], 6);
    rgboffs[2][0] = rgboffs[2][1] = rgboffs[2][2] = 0;

    uint8_t sprgroup_shift, sprgroup_mask, sprgroup_or;
    static const uint8_t gtab[16][3] = {{14, 0x00, 0x01}, {14, 0x01, 0x02}, {13, 0x03, 0x04}, {12, 0x07, 0x08}, {14, 0x01, 0}, {13, 0x03, 0},
                                        {12, 0x07, 0},    {11, 0x0f, 0},    {14, 0x01, 0},    {13, 0x03, 0},    {12, 0x07, 0}, {11, 0x0f, 0},
                                        {13, 0x01, 0},    {12, 0x03, 0},    {11, 0x07, 0},    {10, 0x0f, 0}};
    sprgroup_shift = gtab[mixer[0x4c / 2] & 0x0f][0];
    sprgroup_mask = gtab[mixer[0x4c / 2] & 0x0f][1];
    sprgroup_or = gtab[mixer[0x4c / 2] & 0x0f][2];
    const int sprshadowmask = bit(mixer[0x4c / 2], 2) ? 0x8000 : 0x0000;
    const int sprpixmask = ((1 << sprgroup_shift) - 1) & 0x3fff;
    const int sprshadow = 0x7ffe & sprpixmask;

    int numlayers = 0;
    for (int laynum = TEXT; laynum <= BITMAP; laynum++) {
        const int priority = mixer[0x20 / 2 + laynum] & 0x0f;
        if (bit(enablemask, laynum) && priority != 0) {
            Info& l = layersort[numlayers];
            l.index = uint8_t(laynum);
            l.effpri = uint8_t((priority << 3) | (6 - laynum));
            l.palbase = uint16_t((mixer[0x20 / 2 + laynum] & 0x00f0) << 6);
            l.mixshift = uint8_t((mixer[0x20 / 2 + laynum] >> 8) & 3);
            l.blendmask = uint8_t(blendenable ? ((mixer[0x30 / 2 + laynum] >> 6) & 0xff) : 0);
            l.sprblendmask = compute_sprite_blend(uint8_t(mixer[0x30 / 2 + laynum] & 0x3f));
            l.coloroffs = compute_color_offsets(mixer, bit(mixer[0x3e / 2], laynum), bit(mixer[0x30 / 2 + laynum], 14));
            numlayers++;
        }
    }
    {
        Info& l = layersort[numlayers];
        l.index = BACKGROUND;
        l.effpri = (1 << 3) | 0;
        l.palbase = uint16_t((mixer[0x2c / 2] & 0x00f0) << 6);
        l.mixshift = uint8_t((mixer[0x2c / 2] >> 8) & 3);
        l.blendmask = 0;
        l.sprblendmask = 0;
        l.coloroffs = compute_color_offsets(mixer, bit(mixer[0x3e / 2], 8), bit(mixer[0x3e / 2], 14));
        numlayers++;
    }
    for (int a = 0; a < numlayers; a++)
        for (int i = a + 1; i < numlayers; i++)
            if (layersort[i].effpri > layersort[a].effpri) std::swap(layersort[i], layersort[a]);
    for (int groupnum = 0; groupnum <= sprgroup_mask; groupnum++) {
        const int effgroup = sprgroup_or | groupnum;
        const int priority = mixer[0x00 / 2 + effgroup] & 0x0f;
        const int effpri = (priority << 3) | 7;
        int sprindex = numlayers, dstnum = 0;
        for (int laynum = 0; laynum < numlayers; laynum++) {
            if (effpri > layersort[laynum].effpri && sprindex == numlayers) sprindex = dstnum++;
            layerorder[groupnum][dstnum++] = layersort[laynum];
        }
        Info& s = layerorder[groupnum][sprindex];
        s.index = SPRITES;
        s.effpri = uint8_t(effpri);
        if ((mixer[0x4c / 2] & 3) != 3) s.palbase = uint16_t((mixer[0x00 / 2 + effgroup] & 0x00f0) << 6);
        else s.palbase = uint16_t((mixer[0x4c / 2] & 0x00f0) << 6);
        s.mixshift = uint8_t((mixer[0x00 / 2 + effgroup] >> 8) & 3);
        s.blendmask = 0;
        s.sprblendmask = 0;
        s.coloroffs = compute_color_offsets(mixer, bit(mixer[0x3e / 2], 6), bit(mixer[0x4c / 2], 15));
    }

    const bool sprflipx = bit(snap_spr_ctl_[0x04 / 2], 0), sprflipy = bit(snap_spr_ctl_[0x04 / 2], 1);
    static const uint16_t solid0[W] = {};
    static const std::vector<uint16_t> solidf(W, 0xffff);

    for (int y = 0; y < H; y++) {
        const int spry = sprflipy ? (H - 1 - y) : y;
        const uint16_t* base[8];
        int shift[8] = {};
        for (int l = 0; l < NUM_LAYERS; ++l) {
            if (l == SPRITES) { base[l] = show_sprites ? sprites.data() + size_t(spry) * W : solidf.data(); continue; }
            if (transparent_[size_t(l)][size_t(y)]) base[l] = solid0;
            else base[l] = layers_[size_t(l)].data() + size_t(y) * W;
            shift[l] = (l == SPRITES || l == BACKGROUND) ? 0 : layer_shift(l, y);
        }
        uint32_t* dest = out + size_t(y) * stride;
        for (int x = 0, sprx = sprflipx ? sw - 1 : 0; x < sw; x++, sprx += sprflipx ? -1 : 1) {
            auto pixel = [&](int l) -> int {
                // past the screen edge, repeat the edge column
                const int xx = std::clamp(x - shift[l], 0, sw - 1);
                return base[l][xx];
            };
            const Info* first;
            int laynum, firstpix = 0, shadow = 0;
            const int sprpix = base[SPRITES][sprx];
            const int sprgroup = (sprpix >> sprgroup_shift) & sprgroup_mask;
            for (first = &layerorder[sprgroup][0];; first++) {
                laynum = first->index;
                if (laynum != SPRITES) {
                    firstpix = (laynum == BACKGROUND ? base[BACKGROUND][x] : pixel(laynum)) & 0x1fff;
                    if (firstpix != 0 || laynum == BACKGROUND) break;
                } else {
                    firstpix = sprpix;
                    shadow = ~firstpix & sprshadowmask;
                    if ((firstpix & 0x7fff) != 0x7fff) {
                        firstpix &= sprpixmask;
                        if ((firstpix & 0x7ffe) != sprshadow) break;
                        shadow = 1;
                    }
                }
            }
            firstpix = pal[(first->palbase + ((firstpix >> first->mixshift) & 0xfff0) + (firstpix & 0x0f)) & 0x3fff];
            const int* rgbdelta = &rgboffs[first->coloroffs][0];
            int r = ((firstpix >> 0) & 0x1f) + rgbdelta[0];
            int g = ((firstpix >> 5) & 0x1f) + rgbdelta[1];
            int b = ((firstpix >> 10) & 0x1f) + rgbdelta[2];
            if (first->blendmask != 0) {
                const Info* second;
                int secondpix = 0;
                for (second = first + 1;; second++) {
                    laynum = second->index;
                    if (laynum != SPRITES) {
                        secondpix = (laynum == BACKGROUND ? base[BACKGROUND][x] : pixel(laynum)) & 0x1fff;
                        if (secondpix != 0 || laynum == BACKGROUND) break;
                    } else {
                        secondpix = sprpix;
                        shadow = ~secondpix & sprshadowmask;
                        if ((secondpix & 0x7fff) != 0x7fff) {
                            secondpix &= sprpixmask;
                            if ((secondpix & 0x7ffe) != sprshadow) break;
                            shadow = 1;
                        }
                    }
                }
                if (bit(first->blendmask, laynum) && (laynum != SPRITES || bit(first->sprblendmask, sprgroup))) {
                    secondpix = pal[(second->palbase + ((secondpix >> second->mixshift) & 0xfff0) + (secondpix & 0x0f)) & 0x3fff];
                    r *= 7 - blendfactor; g *= 7 - blendfactor; b *= 7 - blendfactor;
                    rgbdelta = &rgboffs[second->coloroffs][0];
                    r += (((secondpix >> 0) & 0x1f) + rgbdelta[0]) * (blendfactor + 1);
                    g += (((secondpix >> 5) & 0x1f) + rgbdelta[1]) * (blendfactor + 1);
                    b += (((secondpix >> 10) & 0x1f) + rgbdelta[2]) * (blendfactor + 1);
                    r >>= 3; g >>= 3; b >>= 3;
                }
            }
            if (shadow) { r >>= 1; g >>= 1; b >>= 1; }
            r = std::clamp(r, 0, 31); g = std::clamp(g, 0, 31); b = std::clamp(b, 0, 31);
            dest[x] = 0xff000000u | (uint32_t((b << 3) | (b >> 2)) << 16) | (uint32_t((g << 3) | (g >> 2)) << 8) | uint32_t((r << 3) | (r >> 2));
        }
    }
}

// ---------------------------------------------------------------------------
void S32Video::save(StateWriter& w) const
{
    w.put(vram_); w.put(sram_); w.put(pal_); w.put(mixer_);
    w.bytes(sprctl_, 8); w.bytes(sprctl_latched_, 8);
    w.put(sprite_render_count_); w.put(tilebank_ext_); w.put(display_enable_);
    w.put(shown_sram_); w.bytes(shown_ctl_, 8); w.put(shown_valid_);
    w.put(back_sram_); w.bytes(back_ctl_, 8); w.put(back_valid_);
    w.put(buffer_select_);
}

void S32Video::load(StateReader& r)
{
    r.get(vram_); r.get(sram_); r.get(pal_); r.get(mixer_);
    r.bytes(sprctl_, 8); r.bytes(sprctl_latched_, 8);
    r.get(sprite_render_count_); r.get(tilebank_ext_); r.get(display_enable_);
    r.get(shown_sram_); r.bytes(shown_ctl_, 8); r.get(shown_valid_);
    r.get(back_sram_); r.bytes(back_ctl_, 8); r.get(back_valid_);
    r.get(buffer_select_);
}

} // namespace vp::sega
